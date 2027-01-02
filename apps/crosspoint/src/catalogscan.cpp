module;
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QVariant>
#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

module crosspoint.catalogscan;
import crosspoint.profiles;
import reliquary.steamgames;

namespace crosspoint::catalog
{
namespace
{
QStringList genres(const QString &categories)
{
    // XDG Categories also carries desktop environments, menu hints and
    // vendor extensions. Only publish recognized game subcategories.
    static const QHash<QString, QString> labels{
        {"ActionGame", "Action"}, {"AdventureGame", "Adventure"}, {"ArcadeGame", "Arcade"},
        {"BlocksGame", "Blocks"}, {"BoardGame", "Board"}, {"CardGame", "Card"},
        {"Emulator", "Emulator"}, {"KidsGame", "Kids"}, {"LogicGame", "Logic"},
        {"RolePlaying", "Role-playing"}, {"Shooter", "Shooter"}, {"Simulation", "Simulation"},
        {"SportsGame", "Sports"}, {"StrategyGame", "Strategy"}};
    QStringList result;
    for (const auto &category : categories.split(';', Qt::SkipEmptyParts)) {
        const auto label = labels.value(category.trimmed());
        if (!label.isEmpty() && !result.contains(label)) result.append(label);
    }
    return result;
}

struct DesktopEntry {
    QString name, steamId, icon;
    QStringList genres;
};

QString shortcut(const QStringList &words)
{
    // Match a direct Steam invocation, never a title, arbitrary command
    // line containing a URL, or an action sub-menu.
    const auto binary = words.first().section('/', -1);
    if (binary == "steam" || binary == "bazzite-steam") {
        if (words.size() == 3 && words.at(1) == "-applaunch" && words.last().toUInt())
            return QString::number(words.last().toUInt());
        if (words.size() != 2) return {};
    } else if (binary != "flatpak" || words.size() != 4 ||
               words.at(1) != "run" || words.at(2) != "com.valvesoftware.Steam") {
        return {};
    }
    static const QRegularExpression run("^steam://(?:rungameid|run)/([1-9][0-9]{0,9})/?$");
    return run.match(words.last()).captured(1);
}

DesktopEntry read(const QFileInfo &file)
{
    // Flatpak exports are often symlinks to regular desktop files. Never
    // accept a prefix missing a trailing Hidden or NoDisplay override.
    constexpr qint64 limit = 65536;
    const int fd = ::open(QFile::encodeName(file.filePath()), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return {};
    QFile input;
    struct stat info{};
    if (::fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size > limit ||
        !input.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return {};
    }
    const auto data = input.read(limit + 1);
    if (data.size() > limit || data.contains('\0') || !data.isValidUtf8() || input.error() != QFile::NoError) return {};

    bool main = false, application = false, hasExec = false;
    DesktopEntry result;
    for (const auto &line : QString::fromUtf8(data).split('\n')) {
        const auto text = line.trimmed();
        if (text.startsWith('[')) {
            if (main) break;
            main = text == "[Desktop Entry]";
            continue;
        }
        const auto eq = text.indexOf('=');
        if (!main || eq < 1 || text.startsWith('#')) continue;
        const auto key = text.left(eq).trimmed();
        const auto value = text.mid(eq + 1).trimmed();
        if ((key == "Hidden" || key == "NoDisplay") && value != "false") return {};
        if (key == "Type") {
            if (application || value != "Application") return {};
            application = true;
        } else if (key == "Name") {
            result.name = value.simplified();
        } else if (key == "Icon") {
            // Retain the untrusted hint, never look up artwork during a scan.
            if (value.size() <= 4096)
                result.icon = value;
        } else if (key == "Categories") {
            result.genres = genres(value);
        } else if (key == "Exec") {
            if (hasExec) return {};
            hasExec = true;
            const auto words = QProcess::splitCommand(value);
            if (words.isEmpty() || value.count('"') % 2) continue;
            const auto &program = words.first();
            if (program.contains('=') || program.contains('%') ||
                (program.contains('/') && !program.startsWith('/'))) continue;
            result.steamId = shortcut(words);
        }
    }
    return application ? result : DesktopEntry{};
}
}

QVariantList scan(const QString &steam, const QStringList &desktopRoots)
{
    QVariantList result;
    if (QDir::isAbsolutePath(steam)) result = reliquary::steamgames::catalog(steam);
    QHash<QString, qsizetype> installed;
    for (qsizetype i = 0; i < result.size(); ++i) {
        auto row = result.at(i).toMap();
        installed.insert(row.value("id").toString(), i);
        row.insert("source", "Steam");
        result[i] = row;
    }

    QSet<QString> files, ids;
    QVariantList desktop;
    for (const auto &root : desktopRoots) {
        if (!QDir::isAbsolutePath(root)) continue;
        for (const auto &file : QDir(root).entryInfoList({"*.desktop"}, QDir::Files | QDir::CaseSensitive, QDir::Name)) {
            // Higher priority XDG roots can mask a system entry with Hidden.
            if (files.contains(file.fileName())) continue;
            files.insert(file.fileName());
            const auto app = read(file);
            if (app.name.isEmpty()) continue;
            const auto id = app.steamId.isEmpty() ? normalize(file.fileName()) : app.steamId;
            if (const auto it = installed.constFind(id); it != installed.cend()) {
                if (!app.genres.isEmpty() || !app.icon.isEmpty()) {
                    auto row = result.at(*it).toMap();
                    if (!app.icon.isEmpty() && !row.contains("icon"))
                        row.insert("icon", app.icon);
                    auto tags = row.value("genres").toStringList();
                    tags.append(app.genres);
                    tags.removeDuplicates();
                    if (!tags.isEmpty()) row.insert("genres", tags);
                    result[*it] = row;
                }
                continue;
            }
            // A leftover Steam shortcut cannot establish installation.
            static const QRegularExpression valid(R"(\A[A-Za-z0-9_][-A-Za-z0-9_.]{0,127}\z)");
            if (!app.steamId.isEmpty() || ids.contains(id) || editorWindowIds().contains(id) || !validMatch(id) ||
                !valid.match(file.completeBaseName()).hasMatch()) continue;
            ids.insert(id);
            QVariantMap row{{"id", id}, {"name", app.name}, {"source", "Desktop"}};
            if (!app.icon.isEmpty()) row.insert("icon", app.icon);
            if (!app.genres.isEmpty()) row.insert("genres", app.genres);
            desktop.append(row);
        }
    }
    std::stable_sort(desktop.begin(), desktop.end(), [](const auto &a, const auto &b) {
        return a.toMap().value("name").toString().compare(b.toMap().value("name").toString(), Qt::CaseInsensitive) < 0;
    });
    result.append(desktop);
    return result;
}
}
