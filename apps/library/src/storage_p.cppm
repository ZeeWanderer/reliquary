module;
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUuid>
#include <stdexcept>
#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

module library.catalog:storage_p;

namespace storage {
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
[[noreturn]] void fail(const QString &message) { throw std::runtime_error(message.toStdString()); }
inline const QStringList formats{"epub","pdf","cbz","fb2","mobi","azw3","djvu","cbr"};
inline constexpr int currentFormat = 3;
inline const QString pendingName = ".publish-pending.json";

bool isBookPath(const QString &id, const QString &relative)
{
    return !QUuid(id).isNull() && relative.count('/') == 2
        && relative.startsWith("books/" + id.left(2) + "/" + id + ".");
}

// A path alone cannot identify a file across a mount or directory swap.
QString fileIdentity(const QString &path)
{
#ifdef Q_OS_UNIX
    struct stat info;
    if (::lstat(QFile::encodeName(path).constData(), &info) == 0 && S_ISREG(info.st_mode))
        return QString::number(info.st_dev) + "/" + QString::number(info.st_ino);
#else
    const QFileInfo info(path);
    if (info.isFile() && !info.isSymLink() && info.birthTime().isValid())
        return QString::number(info.birthTime().toMSecsSinceEpoch());
#endif
    fail("Cannot verify the identity of a library file.");
}

void syncDirectory(const QString &path)
{
#ifdef Q_OS_UNIX
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        fail("Cannot open the library directory for synchronization.");
    const int result = ::fsync(fd);
    ::close(fd);
    if (result != 0)
        fail("Cannot synchronize the library directory.");
#else
    Q_UNUSED(path);
#endif
}

QString databasePath(const QString &root, bool initialize)
{
    if (root.isEmpty() || !QFileInfo(root).isDir())
        fail("Choose an existing library directory.");
    const QFileInfo file(QDir(root).filePath("catalog.sqlite"));
    if (file.isSymLink())
        fail("The catalog must be a regular file.");
    if (!initialize && !file.isFile())
        fail("No catalog.sqlite found. Select a managed .library folder.");
    return file.absoluteFilePath();
}

QString makeDirectory(const QDir &root, const QString &relative)
{
    QDir current(root);
    for (const auto &name : relative.split('/')) {
        const auto path = current.absoluteFilePath(name);
        const QFileInfo entry(path);
        if (name.isEmpty() || name == "." || name == ".." || entry.isSymLink()
            || (!entry.exists() && !current.mkdir(name))
            || !current.cd(name) || current.canonicalPath() != path)
            fail("Cannot create a safe directory inside the library.");
    }
    return current.absolutePath();
}

QByteArray sha(const QByteArray &bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}
}
