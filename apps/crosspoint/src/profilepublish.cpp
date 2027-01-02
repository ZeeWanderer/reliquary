module;
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QMap>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

module crosspoint.profiles;

namespace crosspoint
{
namespace
{
constexpr int folder = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;

struct Entry {
    dev_t device;
    ino_t inode;
    mode_t mode;
    nlink_t links;
    off_t size;
    time_t seconds;
    long nanos;
    bool operator==(const Entry &) const = default;
};

std::optional<Entry> entry(int fd, const char *name)
{
    struct stat s{};
    if (::fstatat(fd, name, &s, AT_SYMLINK_NOFOLLOW) != 0)
        return std::nullopt;
    return Entry{s.st_dev, s.st_ino, s.st_mode, s.st_nlink, s.st_size, s.st_mtim.tv_sec, s.st_mtim.tv_nsec};
}

// Include hidden files and retain the exact filesystem bytes. A read error
// must never be mistaken for an empty directory or a partial listing.
using Files = QMap<QByteArray, Entry>;
std::optional<Files> files(int fd)
{
    const int scan = ::openat(fd, ".", folder);
    if (scan < 0)
        return std::nullopt;
    DIR *stream = ::fdopendir(scan);
    if (!stream) {
        ::close(scan);
        return std::nullopt;
    }
    auto close = qScopeGuard([&] { ::closedir(stream); });
    Files result;
    for (;;) {
        errno = 0;
        const auto item = ::readdir(stream);
        if (!item) {
            if (errno)
                return std::nullopt;
            return result;
        }
        const QByteArray name(item->d_name);
        if (name == "." || name == "..")
            continue;
        auto info = entry(fd, name.constData());
        if (!info || !S_ISREG(info->mode))
            return std::nullopt;
        result.insert(name, *info);
    }
}
}

bool publishOverrides(const QString &directory, const QJsonObject &index,
                      const QJsonObject &before, const QJsonObject &after)
{
    const auto games = index.value("games").toObject();
    if (!QDir::isAbsolutePath(directory) || directory.contains(QChar::Null) ||
        before.size() != games.size() + 2 || before.size() != after.size())
        return false;
    for (auto it = before.begin(); it != before.end(); ++it) {
        const auto name = it.key();
        if (name.isEmpty() || name.size() > 80 || !name.isValidUtf16() || name.contains(QChar::Null) ||
            (name != "Desktop" && name != "Defaults" && !games.contains(name)) ||
            !it.value().isObject() || !after.value(name).isObject())
            return false;
        const auto previous = it.value().toObject(), edits = after.value(name).toObject();
        std::optional<QJsonObject> definitions;
        for (auto field = edits.begin(); field != edits.end(); ++field) {
            if (previous.value(field.key()) == field.value())
                continue;
            const auto slash = field.key().indexOf('/');
            if (slash <= 0 || slash > 128 || field.key().contains(QChar::Null) ||
                field.key().indexOf('/', slash + 1) >= 0)
                return false;
            // A backup stores actions by value. Undo can also put back a
            // link, but only to a definition owned by this application.
            QJsonValue value = field.value();
            const auto link = value.toObject();
            if (macroReference(link)) {
                const auto id = macroLibrary(index, name);
                if (id.isEmpty() || id != link.value("library")) return false;
                if (!definitions)
                    definitions = readMacroLibrary(directory, id);
                if (!definitions) return false;
                value = definitions->value(link.value("id").toString());
            }
            if (!validProfileValue(field.key().sliced(slash + 1), value))
                return false;
        }
    }
    const auto current = [&] {
        for (auto it = before.begin(); it != before.end(); ++it)
            if (readOverrides(directory, it.key(), index) != it.value().toObject())
                return false;
        return readIndex(directory) == index;
    };
    if (before == after)
        return current();

    // The XDG configuration directory may itself be a symlink. Anchor both
    // sides of the exchange at its target and never follow a profiles link.
    if (!QDir().mkpath(directory))
        return false;
    const auto root = QDir(directory).canonicalPath();
    if (root.isEmpty() || root == "/")
        return false;
    const int parent = ::open(QFile::encodeName(root), folder);
    if (parent < 0)
        return false;
    auto closeParent = qScopeGuard([&] { ::close(parent); });
    const int live = ::openat(parent, "profiles", folder);
    if (live < 0 && errno != ENOENT)
        return false;
    auto closeLive = qScopeGuard([&] { if (live >= 0) ::close(live); });
    const auto original = entry(parent, "profiles");
    if (live >= 0 && (!original || original != entry(live, ".") || ::faccessat(live, ".", W_OK | X_OK, 0)))
        return false;
    auto previous = live < 0 ? std::optional<Files>(Files{}) : files(live);
    if (!previous)
        return false;

    QTemporaryDir work(root + "/.profiles-XXXXXX");
    if (!work.isValid())
        return false;
    const auto target = QFile::encodeName(work.filePath("profiles"));
    if (::mkdir(target, 0700) != 0)
        return false;
    const int stage = ::open(target, folder);
    if (stage < 0)
        return false;
    auto closeStage = qScopeGuard([&] { ::close(stage); });
    for (auto it = after.begin(); it != after.end(); ++it) {
        if (before.value(it.key()) != it.value() && !writeOverrides(work.path(), it.key(), it.value().toObject()))
            return false;
    }
    auto next = files(stage);
    if (!next)
        return false;
    for (auto it = previous->begin(); it != previous->end(); ++it) {
        // An interrupted earlier preparation can leave another hard link.
        // This transaction never writes through the original inode. Only
        // require that its link count stays stable apart from our link.
        if (next->contains(it.key()))
            continue;
        const auto name = it.key().constData();
        if (::linkat(live, name, stage, name, 0) != 0)
            return false;
        ++it->links;
        next->insert(it.key(), it.value());
    }

    if (::fsync(stage) != 0 || !current() || QDir(directory).canonicalPath() != root ||
        entry(AT_FDCWD, target) != entry(stage, ".") || files(stage) != next ||
        (live >= 0 && (files(live) != previous || entry(parent, "profiles") != original)))
        return false;
    if (::renameat2(AT_FDCWD, target, parent, "profiles", live < 0 ? RENAME_NOREPLACE : RENAME_EXCHANGE) != 0)
        return false;

    // The commit point has passed. Never give recursive cleanup ownership
    // of a former live tree. Leave any unexpected late entries intact.
    work.setAutoRemove(false);
    if (::fsync(parent) != 0)
        return true;
    if (live >= 0) {
        for (auto it = previous->cbegin(); it != previous->cend(); ++it) {
            const auto name = it.key().constData();
            if (entry(live, name) == it.value() && entry(stage, name) == next->value(it.key()))
                ::unlinkat(live, name, 0);
        }
        ::rmdir(target);
    }
    ::rmdir(QFile::encodeName(work.path()));
    return true;
}
} // namespace crosspoint
