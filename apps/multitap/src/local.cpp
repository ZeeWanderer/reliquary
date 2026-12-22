module;
#include <QDir>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QVariant>
#include <algorithm>
#include <unistd.h>

module multitap.local;

namespace multitap::local
{
QString steamRoot()
{
    const auto root = QDir::homePath() + "/.steam/steam";
    return QDir(root).exists() ? root : QDir::homePath() + "/.local/share/Steam";
}

namespace
{
int steamProcess(int pid)
{
    QFile stat("/proc/" + QString::number(pid) + "/stat");
    if (!stat.open(QIODevice::ReadOnly)) return stat.exists() ? -1 : 0;
    const auto data = stat.read(80);
    if (!data.startsWith(QByteArray::number(pid) + " (steam) ") || data.contains(") Z ")) return 0;
    return QFileInfo(stat).ownerId() == getuid() ? pid : 0;
}
}

int registeredPid()
{
    QFile file(QDir::homePath() + "/.steam/steam.pid");
    if (!file.open(QIODevice::ReadOnly)) return 0;
    const int pid = file.readLine(32).trimmed().toInt();
    return pid > 0 ? std::max(0, steamProcess(pid)) : 0;
}

int clientPid()
{
    if (const auto pid = registeredPid()) return pid;

    // Steam may already own the display before publishing steam.pid. Check
    // the user process table off the UI thread before offering either launch.
    const QDir proc("/proc");
    const auto entries = proc.entryInfoList({"[0-9]*"}, QDir::Dirs, QDir::NoSort);
    bool unknown = entries.isEmpty();
    for (const auto &entry : entries) {
        if (entry.ownerId() != getuid()) continue;
        const auto pid = steamProcess(entry.fileName().toInt());
        if (pid > 0) return Starting;
        if (pid < 0) unknown = true;
    }
    return unknown ? Unknown : 0;
}

namespace
{
// Read only quoted, scalar VDF fields. The manifest and library metadata
// are local hints, never arguments to a command interpreter.
template <class F> void fields(const QString &path, F accept)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return;
    static const QRegularExpression pair(R"vdf("(\w+)"\s+"((?:\\.|[^"\\])*)")vdf");
    const auto source = QString::fromUtf8(file.read(1024 * 1024));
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
    bool installed = false;
};

Entry read(const QString &folder, const QString &file)
{
    QHash<QString, QString> values;
    fields(folder + "/" + file, [&](const auto &key, const auto &value) { values.tryEmplace(key, value); });
    const auto id = values.value("appid");
    if (!id.toUInt() || id != QString::number(id.toUInt()) || file != "appmanifest_" + id + ".acf") return {};
    Entry result{values.value("name").simplified(), id, values.value("lastplayed").toLongLong()};
    const auto dir = values.value("installdir");
    static const QRegularExpression tool(
        R"(^(Steamworks Common Redistributables|Steam Linux Runtime|Proton(?: |$)|SteamVR$|Steam Controller Configs|Steamworks SDK)|\b(Dedicated Server|SDK Base)$)",
        QRegularExpression::CaseInsensitiveOption);
    // Fully installed, no in-progress uninstall. Reject stale manifests,
    // traversal, redistributables and known compatibility tools.
    result.installed = (values.value("stateflags").toUInt() & 5) == 4 && !result.name.isEmpty() &&
                       !tool.match(result.name).hasMatch() && !dir.isEmpty() && dir != "." && dir != ".." &&
                       !dir.contains('/') && QDir(folder + "/common/" + dir).exists();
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

bool installed(const QString &root, const QString &app)
{
    if (!app.toUInt() || app != QString::number(app.toUInt())) return false;
    for (const auto &folder : libraries(root))
        if (read(folder, "appmanifest_" + app + ".acf").installed) return true;
    return false;
}

QVariantList games(const QString &root)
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
    for (const auto &entry : sorted)
        result << QVariantMap{{"id", entry.id}, {"name", entry.name}};
    return result;
}
}
