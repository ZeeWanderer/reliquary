module;
#include <QCryptographicHash>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QVariantMap>
#include <algorithm>
#include <fcntl.h>
#include <stop_token>
#include <sys/stat.h>
#include <unistd.h>

module crosspoint.commandimport;
import crosspoint.assignments;

namespace crosspoint::commandimport
{
namespace
{
QString clean(const QJsonValue &value, int limit)
{
    const auto text = value.toString().trimmed();
    if (text.size() > limit || !text.isValidUtf16()) return {};
    for (QChar c : text)
        if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format ||
            c == QChar::LineSeparator || c == QChar::ParagraphSeparator)
            return {};
    return text;
}

QString id(const QStringList &parts)
{
    // An imported name is a display label, never a path component.
    return QString::fromLatin1(QCryptographicHash::hash(parts.join(QChar::Null).toUtf8(),
                                                        QCryptographicHash::Sha256).left(16).toHex());
}

struct Action {
    QString name, group, chord, issue;
};

Candidate extract(const QJsonObject &app, const QString &application)
{
    Candidate result;
    result.title = clean(app.value("name"), 200);
    result.source = clean(app.value("applicationId"), 128);
    if (result.source.isEmpty() || result.title.isEmpty()) return {};
    for (const auto &hint : app.value("detection").toArray()) {
        const auto steam = hint.toObject().value("steam").toObject().value("appId").toString();
        if (steam.toUInt() && QString::number(steam.toUInt()) == steam && !result.steam.contains(steam))
            result.steam.append(steam);
        if (result.steam.size() == 16) break;
    }
    result.match = result.steam.contains(application);
    QHash<QString, QString> colors;
    static const QRegularExpression hex(R"(\A#[0-9a-fA-F]{6}\z)");
    for (const auto &c : app.value("categoryColors").toArray()) {
        const auto item = c.toObject();
        const auto color = item.value("hex").toString();
        if (hex.match(color).hasMatch())
            colors.insert(clean(item.value("tag"), 128), color.toLower());
    }

    QHash<QString, int> duplicates;
    QList<Action> actions;
    for (const auto &value : app.value("commands").toArray()) {
        const auto row = value.toObject();
        Action action{clean(row.value("name"), 256), clean(row.value("category"), 128)};
        if (action.name.isEmpty() || action.group.isEmpty() || !row.value("keystroke").isArray()) return {};
        const auto stroke = row.value("keystroke").toArray();
        if (stroke.size() > 16) return {};
        QStringList codes;
        for (const auto &part : stroke) {
            auto code = clean(part, 32);
            if (code.isEmpty()) return {};
            // Each element describes one key. A literal plus in a token
            // must never turn a display string into a multi-key binding.
            if (code.contains('+')) action.issue = "Unbound";
            if (code == "APPKEY") code = "MENU";
            if (code == "NUMSTAR") code = "NUMASTERISK";
            codes << code;
        }
        action.chord = codes.join('+');
        if (actions::commandAction(action.chord).isEmpty()) action.issue = "Unbound";
        ++duplicates[action.group + QChar::Null + action.name];
        actions.append(action);
    }
    QJsonObject bindings, labels, categories;
    for (const auto &action : actions) {
        const auto group = "@" + id({result.source, action.group});
        const auto color = "cmdColor:" + group;
        const bool repeated = duplicates.value(action.group + QChar::Null + action.name) > 1;
        // Use the original chord only to disambiguate otherwise identical
        // commands. Ordinary binding changes preserve existing overrides.
        const auto field = "cmd@" + id({result.source, action.group, action.name,
                                        repeated ? action.chord : QString{}});
        if (bindings.contains(field)) continue;
        bindings.insert(color, colors.value(action.group, "#00ffff"));
        labels.insert(color, action.group);
        bindings.insert(field, action.issue.isEmpty() ? action.chord : QString{});
        labels.insert(field, action.name);
        categories.insert(field, group);
        if (!action.issue.isEmpty())
            result.warnings.append(QVariantMap{{"field", field}, {"keys", action.chord}});
    }
    if (categories.isEmpty() || bindings.size() - categories.size() > 64) return {};
    result.book = {{"version", 1}, {"title", result.title}, {"source", result.source},
                   {"values", bindings}, {"labels", labels}, {"categories", categories}};
    return result;
}
}

QString resource(const QByteArray &index)
{
    if (index.size() > 4096) return {};
    const auto path = QJsonDocument::fromJson(index).object().value("applicationPath").toString();
    static const QRegularExpression valid(R"(\Aassets/[A-Za-z0-9][A-Za-z0-9.\-]{0,96}/applications\.json\z)");
    return valid.match(path).hasMatch() ? path : QString{};
}

Results parse(const QByteArray &bytes, const QString &application, std::stop_token stop)
{
    const Results invalid{{}, "Choose a G HUB applications.json containing game commands."};
    if (bytes.isEmpty() || bytes.size() > maxBytes) return invalid;
    const auto list = QJsonDocument::fromJson(bytes).object().value("applications").toArray();
    if (list.isEmpty() || list.size() > 4096) return invalid;
    Results out;
    qsizetype total = 0;
    for (const auto &entry : list) {
        if (stop.stop_requested()) return {};
        const auto app = entry.toObject();
        const auto count = app.value("commands").toArray().size();
        if (!count) continue;
        total += count;
        if (total > 60000) return invalid;
        if (count > 512 || app.value("categoryColors").toArray().size() > 64 ||
            app.value("detection").toArray().size() > 128) continue;
        auto game = extract(app, application);
        if (!game.book.isEmpty()) out.games.append(std::move(game));
    }
    if (out.games.isEmpty()) return invalid;
    std::stable_sort(out.games.begin(), out.games.end(), [](const auto &a, const auto &b) {
        if (a.match != b.match) return a.match;
        return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    });
    return out;
}

Results file(const QString &path, const QString &application, std::stop_token stop)
{
    const Results bad{{}, "Cannot read this catalog. Choose a local JSON file up to 8 MiB."};
    if (!path.startsWith('/') || path.contains(QChar::Null)) return bad;
    const int fd = ::open(QFile::encodeName(path), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return bad;
    QFile in;
    struct stat info{};
    if (::fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 || info.st_size > maxBytes ||
        !in.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return bad;
    }
    const auto bytes = in.read(maxBytes + 1);
    if (bytes.size() != info.st_size || in.error() != QFile::NoError) return bad;
    return parse(bytes, application, stop);
}
}
