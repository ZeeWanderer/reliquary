module;
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QVariantMap>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

module crosspoint.catalogstore;
import crosspoint.profiles;

namespace crosspoint::catalog
{
namespace
{
constexpr qsizetype maxBytes = 16 * 1024 * 1024;
constexpr qsizetype aliasLimit = 50;
constexpr qsizetype titleLimit = 512;

bool validKey(const QString &id)
{
    if (id.startsWith("Steam:")) {
        const auto number = id.sliced(6).toUInt();
        return number && id == "Steam:" + QString::number(number);
    }
    static const QRegularExpression desktop(R"(\ADesktop:[a-z0-9_][-a-z0-9_.]{0,127}\z)");
    return desktop.match(id).hasMatch();
}

bool title(const QString &name, qsizetype limit)
{
    if (name.isEmpty() || name.size() > limit || !name.isValidUtf16() || name.trimmed() != name)
        return false;
    for (const auto ch : name)
        if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
            return false;
    return true;
}

bool flag(const QString &name)
{
    return name == "favorite" || name == "hidden" || name == "excluded";
}

bool validEntry(const QString &id, const QJsonObject &entry)
{
    const bool manual = id.startsWith("Manual:");
    if (manual ? programKey(entry.value("path").toString()) != id : !validKey(id))
        return false;
    if (!title(entry.value("name").toString(), titleLimit) || entry.value("added").toInteger(-1) < 0)
        return false;
    for (auto it = entry.begin(); it != entry.end(); ++it) {
        if (it.key() == "added" || it.key() == "name")
            continue;
        if (manual && it.key() == "path")
            continue;
        if (manual && it.key() == "match") {
            const auto match = it.value().toString();
            if (!validMatch(match) || normalize(match) != match)
                return false;
        } else if (it.key() == "alias") {
            if (!title(it.value().toString(), aliasLimit))
                return false;
        } else if (it.key() == "completed" && it.value().toBool()) {
            // Preserve the retired flag on existing entries without accepting edits.
            continue;
        } else if (!flag(it.key()) || !it.value().toBool()) {
            return false;
        }
    }
    return true;
}

bool validEntries(const QJsonObject &entries)
{
    for (auto it = entries.begin(); it != entries.end(); ++it)
        if (!validEntry(it.key(), it.value().toObject()))
            return false;
    return true;
}

QString storagePath(const QString &directory)
{
    if (directory.isEmpty() || directory.contains(QChar::Null))
        return {};
    // A symlinked XDG settings directory is fine. Its files must be local
    // regular files, including the writer's lock.
    const QFileInfo root(directory);
    if ((root.exists() || root.isSymLink()) && !root.isDir())
        return {};
    const QFileInfo file(QDir(directory).filePath("library.json"));
    if (file.isSymLink() || (file.exists() && !file.isFile()))
        return {};
    return file.filePath();
}
}

QString key(const QVariantMap &item)
{
    if (item.value("source") == "Manual")
        return programKey(item.value("path").toString());
    const auto raw = item.value("id");
    if (raw.typeId() != QMetaType::QString)
        return {};
    const auto id = item.value("source").toString() + ":" + raw.toString().toLower();
    return validKey(id) ? id : QString{};
}

bool reconcile(QJsonObject &data, const QVariantList &scan, qint64 now)
{
    if (now < 0)
        return false;
    bool changed = false;
    QSet<QString> seen;
    for (const auto &row : scan) {
        const auto item = row.toMap();
        // Only an explicit local selection can register a program.
        if (item.value("source") == "Manual")
            continue;
        const auto id = key(item);
        const auto rawName = item.value("name");
        if (id.isEmpty() || seen.contains(id) || rawName.typeId() != QMetaType::QString)
            continue;
        const auto name = rawName.toString();
        if (!title(name, titleLimit))
            continue;
        seen.insert(id);
        auto entry = data.value(id).toObject();
        if (entry.value("name") == name)
            continue;
        if (entry.isEmpty())
            entry.insert("added", now);
        entry.insert("name", name);
        data.insert(id, entry);
        changed = true;
    }
    return changed;
}

QString edit(QJsonObject &data, const QString &key, const QString &action, const QString &value)
{
    auto entry = data.value(key).toObject();
    if (!validEntry(key, entry))
        return "Select a game in the library first.";
    if (flag(action)) {
        if (value == "on")
            entry.insert(action, true);
        else if (value == "off")
            entry.remove(action);
        else
            return "Choose on or off for this setting.";
    } else if (action == "match" && key.startsWith("Manual:")) {
        const auto match = normalize(value);
        if (value.trimmed().isEmpty())
            entry.remove("match");
        else if (!validMatch(match) || normalize(match) != match)
            return "Enter a window ID such as org.example.Game, without a path.";
        else if (editorWindowIds().contains(match))
            return "Choose the game's window. Crosspoint keeps the previous profile active.";
        else
            entry.insert("match", match);
    } else if (action == "rename") {
        const auto name = value.trimmed();
        if (value.size() > aliasLimit || (!name.isEmpty() && !title(name, aliasLimit)))
            return "Use a single line of up to 50 characters for the game title.";
        if (name.isEmpty())
            entry.remove("alias");
        else
            entry.insert("alias", name);
    } else if (action == "remove") {
        if (!value.isEmpty())
            return "Remove does not take a value.";
        if (entry.contains("excluded"))
            return "Include the game before removing it.";
        data.remove(key);
        return {};
    } else {
        return "Unknown library action.";
    }
    if (data.value(key).toObject() != entry)
        data.insert(key, entry);
    return {};
}

Library load(const QString &directory)
{
    const auto path = storagePath(directory);
    if (path.isEmpty())
        return {{}, "Check that library.json is a regular file in the settings directory."};
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) {
        if (errno == ENOENT)
            return {};
        return {{}, "Cannot open library.json. Check its permissions."};
    }
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return {{}, "Cannot read library.json."};
    }
    struct stat state{};
    if (::fstat(fd, &state) || !S_ISREG(state.st_mode) || state.st_uid != ::geteuid() ||
        (state.st_mode & (S_IWGRP | S_IWOTH)))
        return {{}, "Check the owner and permissions of library.json."};
    if (state.st_size > maxBytes)
        return {{}, "The game library exceeds 16 MiB."};
    const auto bytes = file.read(maxBytes + 1);
    if (file.error() != QFile::NoError || bytes.size() > maxBytes)
        return {{}, "Cannot read library.json."};
    const auto document = QJsonDocument::fromJson(bytes).object();
    const auto entries = document.value("entries");
    if (document.size() != 2 || document.value("version").toInt() != 1 ||
        !entries.isObject() || !validEntries(entries.toObject()))
        return {{}, "Invalid or unsupported library.json. Check the file before saving."};
    return {entries.toObject(), {}};
}

QString save(const QString &directory, const QJsonObject &before, const QJsonObject &after)
{
    const auto check = [&]() -> QString {
        const auto current = load(directory);
        if (!current.error.isEmpty())
            return current.error;
        if (current.data != before)
            return "The game library changed. Reload it and try again.";
        return {};
    };
    if (before == after)
        return check();
    const auto path = storagePath(directory);
    if (path.isEmpty() || !validEntries(after))
        return "Check the library location and game details before saving.";
    const QJsonObject document{{"version", 1}, {"entries", after}};
    const auto bytes = QJsonDocument(document).toJson(QJsonDocument::Compact);
    if (bytes.size() > maxBytes)
        return "The game library exceeds 16 MiB.";
    if (!QDir().mkpath(directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return "Cannot create the game library directory.";
    const QFileInfo guard(path + ".lock");
    QLockFile lock(guard.filePath());
    if (guard.isSymLink() || (guard.exists() && !guard.isFile()) || !lock.tryLock())
        return "Cannot lock the game library. Try again after other edits finish.";
    if (const auto error = check(); !error.isEmpty())
        return error;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
        file.write(bytes) != bytes.size() || !file.commit())
        return "Cannot save the game library. Check available space and permissions.";
    return {};
}
}
