module;
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <QUuid>
#include <cerrno>
#include <fcntl.h>
#include <optional>
#include <stop_token>
#include <sys/stat.h>
#include <unistd.h>

module crosspoint.shortcuts;

namespace crosspoint::shortcuts
{
namespace
{
constexpr qsizetype maxBytes = 1024 * 1024;

bool validId(const QString &id)
{
    const QUuid uuid(id);
    return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id;
}

bool validEntries(const QJsonObject &entries)
{
    QSet<QString> names;
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        const auto entry = it.value().toObject();
        if (!validId(it.key()) || !validate(entry, false).isEmpty())
            return false;
        const auto name = entry.value("name").toString().toCaseFolded();
        if (names.contains(name))
            return false;
        names.insert(name);
    }
    return true;
}

QString storagePath(const QString &directory)
{
    // The XDG directory may be redirected. Never follow a link for the
    // launchable definitions inside it.
    if (directory.isEmpty() || directory.contains(QChar::Null))
        return {};
    const QFileInfo root(directory);
    if (root.exists() && !root.isDir())
        return {};
    const QFileInfo file(QDir(directory).filePath("shortcuts.json"));
    if (file.isSymLink() || (file.exists() && !file.isFile()))
        return {};
    return file.filePath();
}

bool singleLine(const QString &value)
{
    if (value.isEmpty() || !value.isValidUtf16())
        return false;
    for (const auto ch : value)
        if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
            return false;
    return true;
}

QString checkShortcut(const std::optional<QJsonObject> &entries, const QString &id)
{
    if (!validId(id))
        return "Invalid shortcut ID. Select the shortcut again.";
    if (!entries)
        return "Cannot read shortcuts.json. Check the file and its permissions.";
    if (!entries->contains(id))
        return "Shortcut missing. Choose another shortcut or remove the assignment.";
    const auto entry = entries->value(id).toObject();
    if (const auto error = validate(entry, true); !error.isEmpty())
        return QStringLiteral("Edit “%1”. %2").arg(entry.value("name").toString(), error);
    return {};
}
}

bool executable(const QString &path)
{
    const QFileInfo info(path);
    return info.isAbsolute() && info.isFile() && info.isExecutable();
}

QString validate(const QJsonObject &entry, bool checkTarget)
{
    const auto kind = entry.value("kind").toString();
    const auto name = entry.value("name").toString();
    const auto target = entry.value("target").toString();
    if (entry.size() != 4 || !entry.value("arguments").isArray())
        return "Invalid shortcut format.";
    if (kind != "app" && kind != "file" && kind != "folder" && kind != "web")
        return "Choose an application, file, folder or web page.";
    if (name.size() > 30 || !singleLine(name) || name.trimmed() != name)
        return "Use a name of 1–30 characters without outer spaces.";
    const auto args = entry.value("arguments").toArray();
    if (kind != "app" && !args.isEmpty())
        return "Only applications take arguments.";
    for (const auto &arg : args) {
        const auto value = arg.toString();
        if (!arg.isString() || value.size() > 128 || value.contains(QChar::Null) || !value.isValidUtf16())
            return "Use up to 128 characters per argument.";
    }
    if (!singleLine(target))
        return "Enter a target on one line.";
    if (kind == "web") {
        const QUrl url(target, QUrl::StrictMode);
        if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https") || url.host().isEmpty())
            return "Enter a full HTTP or HTTPS address.";
        if (url.authority().contains('@'))
            return "Remove sign-in details from the web address.";
        return {};
    }
    if (!target.startsWith('/'))
        return "Use an absolute path.";
    if (!checkTarget)
        return {};
    const QFileInfo info(target);
    if (kind == "app") {
        if (!executable(target))
            return "Choose an executable application.";
    } else if (kind == "folder") {
        if (!info.isDir() || !info.isReadable() || !info.isExecutable())
            return "Choose an accessible folder.";
    } else {
        if (!info.isFile() || !info.isReadable())
            return "Choose a readable file.";
        if (info.isExecutable() || target.endsWith(".desktop", Qt::CaseInsensitive) ||
            info.canonicalFilePath().endsWith(".desktop", Qt::CaseInsensitive))
            return "Choose a document instead of a program or launcher.";
    }
    return {};
}

std::optional<QJsonObject> read(const QString &directory)
{
    const auto path = storagePath(directory);
    if (path.isEmpty())
        return std::nullopt;
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        if (errno == ENOENT)
            return QJsonObject{};
        return std::nullopt;
    }
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return std::nullopt;
    }
    struct stat state{};
    if (::fstat(fd, &state) || !S_ISREG(state.st_mode) || state.st_uid != ::geteuid() ||
        (state.st_mode & (S_IWGRP | S_IWOTH)) || state.st_size > maxBytes)
        return std::nullopt;
    const auto bytes = file.read(maxBytes + 1);
    if (file.error() != QFile::NoError || bytes.size() > maxBytes)
        return std::nullopt;
    const auto data = QJsonDocument::fromJson(bytes).object();
    if (data.size() != 2 || data.value("version").toInt() != 1 || !data.value("entries").isObject())
        return std::nullopt;
    const auto entries = data.value("entries").toObject();
    return validEntries(entries) ? std::optional{entries} : std::nullopt;
}

bool save(const QString &directory, const QJsonObject &before, const QJsonObject &after)
{
    const auto path = storagePath(directory);
    if (path.isEmpty() || !validEntries(after))
        return false;
    const QJsonObject data{{"version", 1}, {"entries", after}};
    const auto bytes = QJsonDocument(data).toJson(QJsonDocument::Compact);
    if (bytes.size() > maxBytes ||
        !QDir().mkpath(directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return false;
    const QFileInfo guard(path + ".lock");
    QLockFile lock(guard.filePath());
    if (guard.isSymLink() || (guard.exists() && !guard.isFile()) ||
        !lock.tryLock() || read(directory) != before)
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
           file.write(bytes) == bytes.size() && file.commit();
}

QString preflight(const QString &directory, const QStringList &ids, QJsonObject *checked)
{
    if (checked)
        *checked = {};
    if (ids.isEmpty())
        return {};
    const auto entries = read(directory);
    QJsonObject targets;
    for (const auto &id : ids) {
        if (const auto error = checkShortcut(entries, id); !error.isEmpty())
            return error;
        if (checked)
            targets.insert(id, entries->value(id));
    }
    if (checked)
        *checked = targets;
    return {};
}

static QString launchOne(const QString &directory, const QString &id, const QJsonObject &checked, std::stop_token stop)
{
    const auto entries = read(directory);
    if (const auto error = checkShortcut(entries, id); !error.isEmpty())
        return error;

    const auto entry = entries->value(id).toObject();
    if (!checked.isEmpty()) {
        const auto expected = checked.value(id).toObject();
        for (const auto *field : {"kind", "target", "arguments"})
            if (entry.value(field) != expected.value(field))
                return "Shortcut changed during playback. Press again to use the new target.";
    }
    const auto target = entry.value("target").toString();
    QProcess process;
    if (entry.value("kind") == "app") {
        QStringList arguments;
        for (const auto &arg : entry.value("arguments").toArray())
            arguments.append(arg.toString());
        process.setProgram(target);
        process.setArguments(arguments);
    } else {
        process.setProgram("/usr/bin/xdg-open");
        process.setArguments({target});
    }
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    if (stop.stop_requested())
        return "Shortcut cancelled.";
    if (!process.startDetached())
        return "Cannot start the shortcut. Check the application or xdg-open.";
    return {};
}

QString launch(const QString &directory, const QStringList &ids, const QJsonObject &checked, std::stop_token stop)
{
    for (const auto &id : ids) {
        if (stop.stop_requested())
            return "Shortcut cancelled.";
        if (auto issue = launchOne(directory, id, checked, stop); !issue.isEmpty())
            return issue;
    }
    return {};
}
}
