module;
#include <QDir>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QVariant>
#include <algorithm>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

module reliquary.steamgames;

namespace reliquary::steamgames
{
QString steamRoot()
{
    const auto root = QDir::homePath() + "/.steam/steam";
    return QDir(root).exists() ? root : QDir::homePath() + "/.local/share/Steam";
}

namespace
{
// Read only quoted, scalar VDF fields. The manifest and library metadata
// are local hints, never arguments to a command interpreter.
template <class F> void fields(const QString &path, F accept)
{
    constexpr qint64 limit = 1024 * 1024;
    const int fd = ::open(QFile::encodeName(path), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY | O_NOFOLLOW);
    if (fd < 0) return;
    QFile file;
    struct stat info{};
    if (::fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size > limit ||
        !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return;
    }
    const auto bytes = file.read(limit + 1);
    if (bytes.size() > limit || bytes.contains('\0') || file.error() != QFile::NoError) return;
    static const QRegularExpression pair(R"vdf("(\w+)"\s+"((?:\\.|[^"\\])*)")vdf");
    const auto source = QString::fromUtf8(bytes);
    auto it = pair.globalMatch(source);
    while (it.hasNext()) {
        const auto match = it.next();
        auto value = match.captured(2);
        value.replace("\\\"", "\"").replace("\\\\", "\\");
        accept(match.captured(1).toLower(), value);
    }
}

QStringList libraries(const QString &root)
{
    QStringList folders;
    const auto add = [&](const QString &path) {
        const auto folder = QDir(path + "/steamapps").canonicalPath();
        if (!folder.isEmpty() && !folders.contains(folder)) folders << folder;
    };
    add(root);
    fields(root + "/steamapps/libraryfolders.vdf", [&](const auto &key, const auto &path) {
        if (key == "path" && QDir::isAbsolutePath(path)) add(path);
    });
    return folders;
}

struct Entry {
    QString name, id;
    qint64 lastPlayed = 0;
    qint64 sizeBytes = -1;
    bool installed = false;
    QString path;
};

qint64 decimal(const QString &value)
{
    const auto n = value.toLongLong();
    return n >= 0 && value == QString::number(n) ? n : -1;
}

Entry read(const QString &folder, const QString &file)
{
    QHash<QString, QString> values;
    fields(folder + "/" + file, [&](const auto &key, const auto &value) {
        if (key == "appid" || key == "name" || key == "installdir" || key == "stateflags" ||
            key == "lastplayed" || key == "sizeondisk")
            values.tryEmplace(key, value);
    });
    const auto id = values.value("appid");
    if (!id.toUInt() || id != QString::number(id.toUInt()) || file != "appmanifest_" + id + ".acf") return {};
    Entry result{values.value("name").simplified(), id};
    const auto played = decimal(values.value("lastplayed"));
    if (played > 0 && played <= std::numeric_limits<quint32>::max()) result.lastPlayed = played;
    result.sizeBytes = decimal(values.value("sizeondisk"));
    const auto dir = values.value("installdir");
    static const QRegularExpression tool(
        R"(^(Steamworks Common Redistributables|Steam Linux Runtime|Proton(?: |$)|SteamVR$|Steam Controller Configs|Steamworks SDK)|\b(Dedicated Server|SDK Base)$)",
        QRegularExpression::CaseInsensitiveOption);
    // Fully installed, no in-progress uninstall. Reject stale manifests,
    // traversal, redistributables and known compatibility tools.
    result.installed = (values.value("stateflags").toUInt() & 5) == 4 && !result.name.isEmpty() &&
                       !tool.match(result.name).hasMatch() && !dir.isEmpty() && dir != "." && dir != ".." &&
                       !dir.contains('/') && QDir(folder + "/common/" + dir).exists();
    if (result.installed) result.path = folder + "/common/" + dir;
    return result;
}
}

QString title(const QString &root, const QString &app)
{
    for (const auto &folder : libraries(root)) {
        const auto entry = read(folder, "appmanifest_" + app + ".acf");
        if (!entry.name.isEmpty()) return entry.name;
    }
    return "Steam game " + app;
}

QString gameDirectory(const QString &root, const QString &app)
{
    if (!app.toUInt() || app != QString::number(app.toUInt())) return {};
    for (const auto &folder : libraries(root)) {
        const auto entry = read(folder, "appmanifest_" + app + ".acf");
        if (entry.installed) return entry.path;
    }
    return {};
}

bool installed(const QString &root, const QString &app)
{
    return !gameDirectory(root, app).isEmpty();
}

static QVariantList list(const QString &root, bool metadata)
{
    QHash<QString, Entry> unique;
    for (const auto &folder : libraries(root)) {
        for (const auto &file : QDir(folder).entryList({"appmanifest_*.acf"}, QDir::Files, QDir::NoSort)) {
            auto entry = read(folder, file);
            if (entry.installed) unique.insert(entry.id, entry);
        }
    }
    auto sorted = unique.values();
    std::sort(sorted.begin(), sorted.end(), [](const Entry &a, const Entry &b) {
        return a.lastPlayed != b.lastPlayed ? a.lastPlayed > b.lastPlayed
                                            : a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    QVariantList result;
    for (const auto &entry : sorted) {
        QVariantMap item{{"id", entry.id}, {"name", entry.name}};
        if (metadata && entry.lastPlayed) item.insert("lastPlayed", entry.lastPlayed);
        if (metadata && entry.sizeBytes >= 0) item.insert("sizeBytes", entry.sizeBytes);
        result << item;
    }
    return result;
}

QVariantList games(const QString &root) { return list(root, false); }
QVariantList catalog(const QString &root) { return list(root, true); }
}
