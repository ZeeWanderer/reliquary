module;
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

module crosspoint.profiles;
import crosspoint.gamestate;

namespace crosspoint
{
namespace
{
constexpr qsizetype limit = 512 * 1024;

bool hexId(const QString &value, int size)
{
    if (value.size() != size) return false;
    const auto bytes = value.toLatin1();
    return QByteArray::fromHex(bytes).toHex() == bytes;
}

QString digest(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

bool validBook(const QJsonObject &book)
{
    const auto values = book.value("values").toObject();
    const auto labels = book.value("labels").toObject();
    const auto categories = book.value("categories").toObject();
    if (book.value("version").toInt() != 1 || book.value("title").toString().isEmpty() ||
        values.isEmpty() || values.size() > 576 || labels.size() != values.size() ||
        categories.isEmpty() || categories.size() > 512)
        return false;
    int count = 0;
    for (auto it = values.begin(); it != values.end(); ++it) {
        const auto field = it.key();
        const auto label = labels.value(field).toString();
        if (label.isEmpty() || label.size() > 300 || !it.value().isString()) return false;
        if (importedCommand(field)) {
            ++count;
            const auto color = "cmdColor:" + categories.value(field).toString();
            if (!importedColor(color) || !values.contains(color)) return false;
            // Preserve an unsupported shortcut as a remappable, unlit action.
            if (it.value() == "") continue;
        } else if (!importedColor(field)) return false;
        if (!validProfileValue(field, it.value())) return false;
    }
    return count == categories.size();
}
}

bool importedCommand(const QString &field)
{
    return field.startsWith("cmd@") && hexId(field.sliced(4), 32);
}

bool importedColor(const QString &field)
{
    return field.startsWith("cmdColor:@") && hexId(field.sliced(10), 32);
}

QString commandRevision(const QJsonObject &index, const QString &application)
{
    if (application.isEmpty() || game::catalog().find(application)) return {};
    return index.value("commandSets").toObject().value(application).toString();
}

QJsonObject readCommands(const QString &directory, const QString &revision)
{
    if (!hexId(revision, 64)) return {};
    const auto path = directory + "/commands/" + revision + ".json";
    const int fd = ::open(QFile::encodeName(path), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) return {};
    struct stat info{};
    QFile file;
    if (::fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size < 1 || info.st_size > limit ||
        !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return {};
    }
    const auto bytes = file.read(limit + 1);
    if (file.error() != QFile::NoError || bytes.size() != info.st_size || digest(bytes) != revision)
        return {};
    const auto book = QJsonDocument::fromJson(bytes).object();
    return validBook(book) ? book : QJsonObject{};
}

// Publish the immutable data before the ordinary editor commit references it.
// A failed index write therefore leaves the preceding selection usable.
QString saveCommands(const QString &directory, const QJsonObject &book)
{
    if (!validBook(book)) return {};
    const auto bytes = QJsonDocument(book).toJson(QJsonDocument::Compact);
    if (bytes.size() > limit) return {};
    const auto revision = digest(bytes);
    const auto path = directory + "/commands";
    QSaveFile file(path + "/" + revision + ".json");
    if (!QDir().mkpath(path) || !file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
        file.write(bytes) != bytes.size() || !file.commit()) return {};
    return revision;
}
}
