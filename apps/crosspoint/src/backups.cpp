module;
#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSet>
#include <QStringList>
#include <QUuid>
#include <QVariantMap>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <functional>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

module crosspoint.profiles;
import crosspoint.gamestate;
import crosspoint.effects;
import crosspoint.lightsync;
import crosspoint.typing;
import crosspoint.keycontrols;
import crosspoint.assignments;
import crosspoint.voice;
import crosspoint.acoustics;

namespace crosspoint
{
bool validProfileValue(const QString &field, const QJsonValue &value)
{
    static const auto values = [] {
        auto all = factory()["values"].toMap();
        // A custom typing background follows baseColor until explicitly set.
        all.insert(typing::echo.rest, all.value("baseColor"));
        all.insert(typing::ripple.rest, all.value("baseColor"));
        for (const auto &source : game::catalog().all())
            all.insert(commandDefaults(source.appId()));
        return all;
    }();
    static const auto keys = [] {
        QSet<QString> codes;
        for (const auto &key : keyboard())
            codes.insert(QString::fromLatin1(key.name));
        return codes;
    }();
    const auto text = value.toString();
    if (field.startsWith("k:") || field.startsWith("g:"))
        return validPaintField(field, text);
    if (field == "syncLighting")
        return value.isBool() && value.toBool();
    if (field.startsWith("block:"))
        return value.isBool() && gameMode::editable(field.sliced(6));
    if (importedColor(field))
        return validRgb(text);
    if (field.startsWith("cmd:") || importedCommand(field)) {
        if (field.size() <= 4 || field.size() > 48 || !value.isString())
            return false;
        for (const auto &key : text.split('+'))
            if (!keys.contains(key) && !actions::commandKey(key))
                return false;
        return true;
    }
    if (!values.contains(field))
        return false;
    static const auto bindings = [] {
        QStringList names;
        for (const auto &source : game::catalog().all())
            names.append(source.keyFields());
        return names;
    }();
    if (bindings.contains(field))
        return value.isString() && keys.contains(text);
    if (field.startsWith("voice"))
        return voice::valid(field, value);
    if (field == "stereoStage" || field == "surroundRoom")
        return audio::validStage(field, text);
    if (field == "waveDirection")
        return waveDirection(text).has_value();
    if (field == "pattern")
        return Lighting::builtInPattern(text) || Keyframes::parse(value.toObject()).has_value();
    if (field == "sampler")
        return validSampler(value.toObject());
    if (field == "dpi")
        return validSensitivity(value.toObject());
    if (field == "vizMode")
        return text == "fixed" || text == "reactive" || text == "gradient";
    if (field == "typing")
        return text == "off" || text == "echo" || text == "ripple";
    if (panelFor(field) == "buttons" || panelFor(field) == "assignments")
        return actions::valid(field, value.toVariant());
    if (values.value(field).typeId() == QMetaType::Bool)
        return value.isBool();
    if (values.value(field).typeId() == QMetaType::QString)
        return validRgb(text);
    const int n = value.toInt(-100);
    if (field == "rate")
        return n == 125 || n == 250 || n == 500 || n == 1000;
    if (const auto timing = lightingTime(field))
        return timing->contains(n);
    if (field == "stars")
        return n >= 5 && n <= 100;
    if (field.startsWith("eq"))
        return n >= -12 && n <= 12;
    return n >= 0 && n <= 100;
}

namespace
{
constexpr qsizetype maxBytes = 16 * 1024 * 1024;

bool validFields(const QJsonObject &edits)
{
    for (auto it = edits.begin(); it != edits.end(); ++it) {
        const auto slash = it.key().indexOf('/');
        if (slash < 1 || slash > 128 || it.key().indexOf('/', slash + 1) >= 0 ||
            !validProfileValue(it.key().sliced(slash + 1), it.value()))
            return false;
    }
    return lightsync::valid(edits);
}

// The configured root can be a symlink. Pin the backups folder while
// accessing its contents and never follow a link below the root.
int openBackups(const QString &directory, bool create = false)
{
    if (directory.isEmpty() || directory.contains(QChar::Null))
        return -1;
    const auto path = QFile::encodeName(directory + "/backups");
    if (create && (!QDir().mkpath(directory) || (::mkdir(path, 0700) && errno != EEXIST)))
        return -1;
    return ::open(path, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
}

bool validId(const QString &id)
{
    const QUuid key(id);
    return !key.isNull() && key.toString(QUuid::WithoutBraces) == id;
}

QByteArray readFile(int folder, const QByteArray &name, struct stat &info)
{
    const int fd = ::openat(folder, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
        return {};
    auto close = qScopeGuard([&] { ::close(fd); });
    QFile file;
    if (::fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size < 0 || info.st_size > maxBytes ||
        !file.open(fd, QIODevice::ReadOnly))
        return {};
    auto bytes = file.read(info.st_size + 1);
    if (file.error() != QFile::NoError || bytes.size() != info.st_size)
        return {};
    // An empty damaged file is still an entry the editor can remove.
    return bytes.isEmpty() ? QByteArray("") : bytes;
}
}

QStringList backupIds(const QString &directory, bool *complete)
{
    const int fd = openBackups(directory);
    if (complete) *complete = fd < 0 && errno == ENOENT;
    if (fd < 0)
        return {};
    DIR *entries = ::fdopendir(fd);
    if (!entries) {
        ::close(fd);
        return {};
    }
    auto close = qScopeGuard([&] { ::closedir(entries); });
    QStringList ids;
    bool inspected = true;
    for (;;) {
        errno = 0;
        const auto *entry = ::readdir(entries);
        if (!entry) {
            if (complete) *complete = inspected && errno == 0;
            break;
        }
        const QByteArray name(entry->d_name);
        if (name.size() != 41 || !name.endsWith(".json"))
            continue;
        const auto id = QString::fromLatin1(name.first(36));
        struct stat info{};
        if (!validId(id)) continue;
        if (::fstatat(fd, name, &info, AT_SYMLINK_NOFOLLOW))
            inspected = false;
        else if (S_ISREG(info.st_mode))
            ids.append(id);
    }
    ids.sort();
    return ids;
}

QByteArray readBackup(const QString &directory, const QString &id)
{
    if (!validId(id))
        return {};
    const int fd = openBackups(directory);
    if (fd < 0)
        return {};
    auto close = qScopeGuard([&] { ::close(fd); });
    struct stat info{};
    return readFile(fd, id.toLatin1() + ".json", info);
}

bool saveBackup(const QString &directory, const QString &id, const QByteArray &bytes)
{
    if (!validId(id) || bytes.isNull() || bytes.size() > maxBytes)
        return false;
    const int folder = openBackups(directory, true);
    if (folder < 0)
        return false;
    auto close = qScopeGuard([&] { ::close(folder); });
    const auto temp = "." + QUuid::createUuid().toByteArray(QUuid::Id128);
    const int fd = ::openat(folder, temp, O_WRONLY | O_CLOEXEC | O_CREAT | O_EXCL, 0600);
    if (fd < 0)
        return false;
    auto cleanup = qScopeGuard([&] { ::close(fd); ::unlinkat(folder, temp, 0); });
    QFile file;
    return file.open(fd, QIODevice::WriteOnly) && file.write(bytes) == bytes.size() &&
           file.flush() && !::fsync(fd) &&
           !::renameat2(folder, temp, folder, id.toLatin1() + ".json", RENAME_NOREPLACE);
}

bool discardBackup(const QString &directory, const QString &id, const QByteArray &expected)
{
    if (!validId(id) || expected.isNull())
        return false;
    const int folder = openBackups(directory);
    if (folder < 0)
        return false;
    auto close = qScopeGuard([&] { ::close(folder); });
    const auto name = id.toLatin1() + ".json";
    struct stat before{}, current{};
    const auto bytes = readFile(folder, name, before);
    return !bytes.isNull() && bytes == expected && !::fstatat(folder, name, &current, AT_SYMLINK_NOFOLLOW) &&
           before.st_dev == current.st_dev && before.st_ino == current.st_ino && !::unlinkat(folder, name, 0);
}

std::optional<QJsonObject> freezeBackup(const QJsonObject &index, const QString &name, QJsonObject edits,
                                       const std::function<std::optional<QJsonObject>(const QString &)> &read)
{
    std::optional<QJsonObject> entries;
    const auto library = macroLibrary(index, name);
    for (auto it = edits.begin(); it != edits.end(); ++it) {
        const auto link = it.value().toObject();
        if (link["type"] != "macroLink")
            continue;
        if (!read || !macroReference(link) || link["library"] != library)
            return std::nullopt;
        if (!entries)
            entries = read(library);
        const auto key = link["id"].toString();
        if (!entries || !entries->value(key).isObject())
            return std::nullopt;
        it.value() = entries->value(key);
    }
    return edits;
}

QByteArray backupDocument(const QString &identity, const QString &name, const QString &description,
                          const QJsonObject &edits)
{
    if (QUuid(identity).isNull() || name.isEmpty() || name.size() > 80 ||
        description.size() > 100 || !validFields(edits))
        return {};
    const auto bytes = QJsonDocument(QJsonObject{
        {"version", lightsync::currentVersion}, {"identity", identity}, {"name", name}, {"description", description},
        {"created", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}, {"edits", edits}
    }).toJson(QJsonDocument::Compact);
    return bytes.size() <= maxBytes ? bytes : QByteArray{};
}

QJsonObject parseBackup(const QByteArray &bytes)
{
    if (bytes.size() > maxBytes)
        return {};
    auto data = QJsonDocument::fromJson(bytes).object();
    const auto name = data.value("name").toString();
    const int version = data.value("version").toInt();
    if (version < 1 || version > lightsync::currentVersion)
        return {};
    if (version < lightsync::currentVersion && data.value("edits").isObject())
        data.insert("edits", lightsync::upgrade(data.value("edits").toObject(), version));
    if (data.size() != 6 ||
        QUuid(data["identity"].toString()).isNull() || name.isEmpty() || name.size() > 80 ||
        !data["description"].isString() || data["description"].toString().size() > 100 ||
        !QDateTime::fromString(data["created"].toString(), Qt::ISODateWithMs).isValid() ||
        !data["edits"].isObject() || !validFields(data["edits"].toObject()))
        return {};
    return data;
}
} // namespace crosspoint
