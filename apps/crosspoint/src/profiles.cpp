module;
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QVariantMap>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QRegularExpression>
#include <QSet>
#include <QLockFile>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <functional>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

module crosspoint.profiles;
import crosspoint.gamestate;
import crosspoint.acoustics;
import crosspoint.voice;
import crosspoint.effects;
import crosspoint.lightsync;
import crosspoint.typing;
import crosspoint.assignments;

namespace crosspoint
{
QVariantMap factory()
{
    QVariantMap keys;
    const QStringList groups{"Movement", "Actions", "Shortcuts", "Numbers"};
    const QList<QStringList> codes{{"W", "A", "S", "D", "SPACEBAR", "LSHIFT", "LCTRL"},
                                   {"E", "R", "F", "Q", "G", "V", "C", "X"},
                                   {"M", "I", "TAB", "ESCAPE", "ENTER"},
                                   {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"}};
    for (int group = 0; group < groups.size(); ++group)
        for (const auto &key : codes[group])
            keys[key] = QVariantList{QVariantMap{{"group", group}, {"action", groups[group]}}};
    const QVariantMap dpi{{"levels", QVariantList{800, 1200, 1600, 2400, 3200}},
                          {"defaultDpi", 1600}, {"shiftDpi", 800}};
    QVariantMap values{{"brightness", 100}, {"baseColor", "#00ffff"},
                             {"pattern", "fixed"}, {"period", 5000}, {"saturation", 100}, {"reverse", false},
                             {"waveDirection", "right"},
                             {"rippleColor", "#5e5e5e"}, {"ripplePeriod", 20},
                             {"skyColor", "#0000ff"}, {"starColor", "#ffff00"}, {"stars", 20}, {"starPeriod", 1000},
                             {"patternColor", "#ffffff"}, {typing::echo.press, "#00ffff"}, {typing::echo.fade, 4000},
                             {typing::ripple.press, "#00ffff"}, {typing::ripple.fade, 4000},
                             {"typing", "off"}, {"sampler", samplerDefaults()},
                             {"screenBoost", 0}, {"screenSmooth", false},
                             {"dpi", dpi}, {"rate", 1000}};
    for (const auto mouse : {false, true})
        values.insert(actions::shiftField(mouse), false);
    for (const auto &field : actions::fields(true) + actions::fields(false))
        values.insert(field, actions::fallback(field));
    values.insert(visualDefaults());
    values.insert(audio::defaults());
    values.insert(voice::defaults());
    return {{"groups", groups}, {"keys", keys}, {"values", values}};
}

// Only a game profile receives these fields. A shortcut is a lighting
// label, independent of the source of live game events.
QVariantMap commandDefaults(const QString &application, const QJsonObject &book)
{
    QVariantMap fields{{"commandLighting", false}, {"cmdColor:Custom", "#00ffff"}};
    if (const auto *source = game::catalog().find(application)) {
        fields.insert(source->defaults());
        fields.insert(source->commands());
        fields.insert(source->palette());
    } else {
        fields.insert(book.value("values").toObject().toVariantMap());
    }
    return fields;
}

QVariantMap commandCategories(const QString &application, const QJsonObject &book)
{
    if (const auto *source = game::catalog().find(application))
        return source->categories();
    return book.value("categories").toObject().toVariantMap();
}

// The editor and the HID worker both resolve the underlying colors here.
// Explicit per-key paint wins over a group at the same profile level.
// "inherited" is the result of clearing just that field, keeping siblings.
QVariantMap keyPalette(const QVariantMap &base, const QVariantMap &local, const QVariantMap &commands,
                       const QVariantMap &categoryIds)
{
    static const auto defaults = factory();
    const auto values = defaults.value("values").toMap();
    const auto keys = defaults.value("keys").toMap();
    const auto get = [&](const QString &name) {
        return local.value(name, base.value(name, values.value(name)));
    };
    const auto mode = get("typing").toString();
    const auto &reaction = typing::fields(mode);
    const bool starlight = get("pattern") == "starlight";
    const bool ripple = get("pattern") == "keyboardRipple";
    const auto baseColor = get("baseColor");
    const auto patternColor = starlight ? get("skyColor") : ripple ? get("rippleColor") : baseColor;
    QVariantMap inherited, colors, painted;
    QVariantMap result;
    // Resolve dormant reactions too. The inspector and an edit to an inactive
    // effect must use its own contrast fallback, regardless of the active one.
    for (const auto *fields : {&typing::echo, &typing::ripple}) {
        const auto rest = base.value(fields->rest, baseColor);
        inherited[fields->rest] = rest;
        result[fields->rest] = local.value(fields->rest, rest);
        const auto against = starlight || ripple ? patternColor : result.value(fields->rest);
        const auto accent = values.value(fields->press);
        const bool sameColor = against.toString().compare(accent.toString(), Qt::CaseInsensitive) == 0;
        inherited[fields->press] = base.value(fields->press, sameColor ? QVariant("#ff0000") : accent);
        result[fields->press] = local.value(fields->press, inherited.value(fields->press));
    }
    const auto background = starlight || ripple || mode == "off" ? patternColor : result.value(reaction.rest);
    const auto count = defaults.value("groups").toStringList().size();
    for (int i = 0; i < count; ++i) {
        const auto group = "g:" + QString::number(i);
        inherited[group] = base.value(group, background);
        colors[group] = local.value(group, inherited.value(group));
        if (local.contains(group) || base.contains(group))
            painted[group] = true;
    }
    for (auto it = keys.cbegin(); it != keys.cend(); ++it) {
        const auto key = "k:" + it.key();
        const auto group = "g:" + it.value().toList().first().toMap().value("group").toString();
        inherited[key] = local.value(group, base.value(key, colors.value(group)));
        colors[key] = local.value(key, inherited.value(key));
        if (painted.contains(group) || local.contains(key) || base.contains(key))
            painted[key] = true;
    }
    // Unassigned positions also have LEDs and may have individual edits.
    for (const auto &layer : {base, local}) {
        for (auto it = layer.cbegin(); it != layer.cend(); ++it) {
            if (it.key().startsWith("k:") && !inherited.contains(it.key())) {
                inherited[it.key()] = base.value(it.key(), background);
                colors[it.key()] = local.value(it.key(), inherited.value(it.key()));
                painted[it.key()] = true;
            }
        }
    }
    QVariantMap categories;
    if (!commands.isEmpty() && local.value("commandLighting").toBool()) {
        auto catalog = categoryIds;
        if (catalog.isEmpty()) {
            for (const auto &source : game::catalog().all()) {
                const auto &fields = source.defaults();
                if (!fields.isEmpty() && commands.contains(fields.firstKey())) {
                    catalog = source.categories();
                    break;
                }
            }
        }
        // A changed binding wins over the original shortcut on the same
        // key. Equal-priority collisions use stable command-name order.
        for (const auto *layer : {&local, &commands}) {
            for (auto it = layer->cbegin(); it != layer->cend(); ++it) {
                // Overrides from detached catalogs are dormant until the same
                // command returns. They must never become custom bindings.
                if (!(it.key().startsWith("cmd:") || (it.key().startsWith("cmd@") && commands.contains(it.key()))) ||
                    (layer == &commands && local.contains(it.key())))
                    continue;
                const auto category = commands.contains(it.key())
                    ? catalog.value(it.key()).toString() : QStringLiteral("Custom");
                const auto field = "cmdColor:" + category;
                const auto color = local.value(field, commands.value(field));
                for (const auto &code : it.value().toString().split('+', Qt::SkipEmptyParts)) {
                    const auto key = "k:" + code;
                    // The factory group map covers only some of the LEDs.
                    // Output-only keys never acquire a synthetic light.
                    if (categories.contains(key) || base.contains(key) || !validPaintField(key, color.toString()))
                        continue;
                    const auto assignments = keys.value(code).toList();
                    if (!assignments.isEmpty()) {
                        const auto group = "g:" + assignments.first().toMap().value("group").toString();
                        if (painted.contains(group))
                            continue;
                    }
                    categories[key] = category;
                    inherited[key] = color;
                    colors[key] = local.value(key, color);
                    painted[key] = true;
                }
            }
        }
    }
    result.insert({{"colors", colors}, {"inherited", inherited}, {"painted", painted}, {"categories", categories},
                   {"background", background}, {"restField", reaction.rest}, {"pressField", reaction.press},
                   {"fadeField", reaction.fade}});
    return result;
}

QJsonObject outputPlans(const QJsonObject &index)
{
    const auto stored = index.value("profileOutputs").toObject();
    const auto games = index.value("games").toObject();
    QJsonObject plans;
    for (auto it = stored.begin(); it != stored.end(); ++it) {
        if (it.key() != "Desktop" && it.key() != "Defaults" && !games.contains(it.key()))
            continue;
        const auto devices = it.value().toObject();
        QJsonObject accepted;
        for (auto d = devices.begin(); d != devices.end(); ++d) {
            const auto key = d.key().toLatin1();
            if (key.size() == 24 && QByteArray::fromHex(key).toHex() == key &&
                (d.value() == "lighting" || d.value() == "typing" || d.value() == "dpi"))
                accepted.insert(d.key(), d.value());
        }
        if (!accepted.isEmpty()) plans.insert(it.key(), accepted);
    }
    return plans;
}

QJsonObject activeOutputPlans(const QJsonObject &plans, const QJsonObject &locks, const QString &active)
{
    auto result = plans.value("Defaults").toObject();
    for (auto it = plans.begin(); it != plans.end(); ++it) {
        if (it.key() == "Defaults") continue;
        const auto units = it.value().toObject();
        for (auto unit = units.begin(); unit != units.end(); ++unit) {
            const auto panel = unit.value() == "dpi" ? "/sensitivity" : "/lighting";
            if (locks.value(unit.key() + panel).toString(active) != it.key())
                continue;
            if (unit.value() != "lighting" || result.value(unit.key()) != "typing")
                result.insert(unit.key(), unit.value());
        }
    }
    return result;
}

void setOutputPlan(QJsonObject &index, const QString &owner, const QString &unit, const QString &mode)
{
    auto plans = index.value("profileOutputs").toObject();
    auto devices = plans.value(owner).toObject();
    if (mode == "lighting" && devices.value(unit) == "typing") return;
    devices.insert(unit, mode);
    plans.insert(owner, devices);
    index.insert("profileOutputs", plans);
}

void forgetOutput(QJsonObject &index, const QString &unit, bool typingOnly)
{
    auto plans = index.value("profileOutputs").toObject();
    for (const auto &owner : plans.keys()) {
        auto devices = plans.value(owner).toObject();
        if (typingOnly) {
            if (devices.value(unit) != "typing") continue;
            devices.insert(unit, "lighting");
        } else {
            devices.remove(unit);
        }
        if (devices.isEmpty()) plans.remove(owner);
        else plans.insert(owner, devices);
    }
    if (plans.isEmpty()) index.remove("profileOutputs");
    else index.insert("profileOutputs", plans);
}

QMap<QString, bool> keyboardSettings(const QJsonObject &index)
{
    QMap<QString, bool> result;
    const auto prefs = index.value("keyboards").toObject();
    for (auto it = prefs.begin(); it != prefs.end(); ++it) {
        const auto key = it.key().toLatin1();
        if (key.size() == 24 && QByteArray::fromHex(key).toHex() == key &&
            (it.value() == "lighting" || it.value() == "typing"))
            result.insert(it.key(), it.value() == "typing");
    }
    // Inventory and revocation include permissions for inactive profiles.
    const auto plans = outputPlans(index);
    for (const auto &entry : plans) {
        const auto devices = entry.toObject();
        for (auto it = devices.begin(); it != devices.end(); ++it)
            if (it.value() != "dpi")
                result.insert(it.key(), it.value() == "typing" || result.value(it.key()));
    }
    return result;
}

// Keep the same limited projection for local diagnostics and the owner query.
// Arbitrary output messages may contain profile names and device paths.
QVariantMap observedLighting(const QVariantMap &state, const QString &unit, bool typing)
{
    const auto flag = [&](const char *field) { return state.value(unit + field).toBool(); };
    const bool allowed = typing && flag("/typing");
    const bool listening = allowed && flag("/listening");
    const auto phase = flag("/busy") ? "applying" : flag("/waitingForKeyboard") ? "waiting" :
                       flag("/error") ? "error" : flag("/enabled") ? "active" : "starting";
    QVariantMap result{{"lighting", QString::fromLatin1(phase)}, {"listening", listening}};
    const auto reason = state.value(unit + "/lightingIssue").toString();
    if (!flag("/busy") && (flag("/waitingForKeyboard") || flag("/error")) &&
        (reason == "readTimeout" || reason == "claimTimeout" || reason == "frameTimeout" ||
         reason == "releaseUnconfirmed"))
        result.insert("reason", reason);
    const auto effect = state.value(unit + "/mode").toString();
    if (effect == "echo" || effect == "ripple" || effect == "off")
        result.insert("effect", effect);
    return result;
}

QString savedKeyboardLink(const QJsonObject &index, const QString &id)
{
    const auto link = index.value("keyboardLinks").toObject().value(id).toString();
    return link == "USB" || link == "LIGHTSPEED" ? link : QString{};
}

QSet<QString> keyboardGrants(const QJsonObject &index, const QString &name)
{
    QSet<QString> result;
    const auto grants = index.value(name).toObject();
    for (auto it = grants.begin(); it != grants.end(); ++it) {
        const auto key = it.key().toLatin1();
        if (key.size() == 24 && QByteArray::fromHex(key).toHex() == key && it.value().toBool())
            result.insert(it.key());
    }
    return result;
}

QString normalize(QString id)
{
    id = id.trimmed().toLower();
    if (id.endsWith(".desktop"))
        id.chop(8);
    for (const auto &source : game::catalog().all())
        if (id == source.key)
            return source.appId();
    if (id.startsWith("steam_app_"))
        return id.mid(10);
    return id;
}

const QStringList &editorWindowIds()
{
    static const QStringList ids{"crosspoint", "org.reliquary.crosspoint", "crosspoint-editor"};
    return ids;
}

bool validMatch(const QString &normalized)
{
    static const QRegularExpression valid(R"(\A[a-z0-9_][-a-z0-9_.]{0,127}\z)");
    return valid.match(normalized).hasMatch();
}

QStringList applicationIds(const QJsonObject &index, const QString &profile)
{
    const auto owner = gameOwner(index, profile);
    const auto id = index.value("games").toObject().value(owner).toString();
    if (id.isEmpty())
        return {};
    QStringList ids{id};
    const auto others = index.value("alternateIds").toObject().value(owner).toArray();
    for (const auto &entry : others)
        if (entry.isString() && !entry.toString().isEmpty())
            ids.append(entry.toString());
    return ids;
}
namespace
{
// Only a genuinely absent file gets the default value. A redirected or
// unreadable entry must never turn into a blank profile on the next save.
std::optional<QJsonObject> object(const QString &path, bool &missing)
{
    const int fd = ::open(QFile::encodeName(path), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    missing = fd < 0 && errno == ENOENT;
    if (fd < 0)
        return std::nullopt;
    QFile file;
    struct stat state{};
    if (::fstat(fd, &state) || !S_ISREG(state.st_mode) ||
        !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return std::nullopt;
    }
    const auto doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject() || file.error() != QFile::NoError)
        return std::nullopt;
    return doc.object();
}
bool write(const QString &path, const QJsonObject &value)
{
    const auto data = QJsonDocument(value).toJson(QJsonDocument::Compact);
    QSaveFile file(path);
    return QDir().mkpath(QFileInfo(path).path()) && file.open(QIODevice::WriteOnly) &&
           file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
           file.write(data) == data.size() && file.commit();
}
QString pathFor(const QString &directory, const QString &title)
{
    // User-supplied titles can contain slashes and non-ASCII characters.
    const auto id = QCryptographicHash::hash(title.toUtf8(), QCryptographicHash::Sha256).toHex();
    return directory + "/profiles/" + QString::fromLatin1(id) + ".json";
}
QString presetFile(const QString &directory, Preset kind)
{
    switch (kind) {
    case Preset::Macro: return directory + "/macros.json";
    case Preset::GameMode: return directory + "/game-mode.json";
    case Preset::KeySet: return directory + "/designs.json";
    case Preset::Equalizer: return directory + "/equalizers.json";
    case Preset::Voice: return directory + "/voices.json";
    case Preset::VoiceEffects: return directory + "/voice-effects.json";
    case Preset::Sensitivity: return directory + "/sensitivity.json";
    case Preset::Animation: return directory + "/animations.json";
    }
    Q_UNREACHABLE();
}
} // namespace

// Only opened on demand. The resident process sees the resulting profile
// edits, regardless of how many presets are saved.
std::optional<QJsonObject> readPresets(const QString &directory, Preset kind)
{
    bool missing;
    auto stored = object(presetFile(directory, kind), missing);
    if (missing)
        return QJsonObject{};
    if (!stored || !validPresets(kind, *stored))
        return std::nullopt;
    return stored;
}
bool savePresets(const QString &directory, Preset kind, const QJsonObject &before, const QJsonObject &after)
{
    if (!validPresets(kind, after) || !QDir().mkpath(directory))
        return false;
    const auto path = presetFile(directory, kind);
    QLockFile lock(path + ".lock");
    return lock.tryLock() && readPresets(directory, kind) == before && write(path, after);
}
std::optional<QJsonObject> readIndex(const QString &directory)
{
    bool missing;
    auto index = object(directory + "/profiles.json", missing);
    if (missing)
        return QJsonObject{};
    if (!index || !index->value("games").isObject() || !validVariants(*index))
        return std::nullopt;
    const int version = index->value("version").toInt();
    if (version != 2 && !(version == 1 && index->value("profiles").isObject()))
        return std::nullopt;
    return index;
}
bool saveIndex(const QString &directory, QJsonObject value)
{
    if (!validVariants(value))
        return false;
    // Finish the original inline format only when every override has a
    // durable file. A retry never overwrites a more recent per-profile edit.
    const auto inlineValues = value.take("profiles").toObject();
    for (auto it = inlineValues.begin(); it != inlineValues.end(); ++it) {
        if (!it.value().isObject())
            return false;
        if (!QFile::exists(pathFor(directory, it.key())) &&
            !writeOverrides(directory, it.key(), lightsync::upgrade(it.value().toObject())))
            return false;
    }
    value.insert("version", 2);
    if (!value.contains("games"))
        value.insert("games", QJsonObject{});
    return write(directory + "/profiles.json", value);
}
namespace
{
std::optional<QJsonObject> decodeOverrides(const std::optional<QJsonObject> &entry, bool missing,
                                           const QString &name, const QJsonObject &index)
{
    if (missing)
        return lightsync::upgrade(index.value("profiles").toObject().value(name).toObject());
    if (!entry || entry->value("name") != name || !entry->value("edits").isObject())
        return std::nullopt;
    const auto edits = entry->value("edits").toObject();
    if (!entry->contains("version"))
        return lightsync::upgrade(edits);
    const int version = entry->value("version").toInt();
    if (version < 2 || version > lightsync::currentVersion)
        return std::nullopt;
    return lightsync::upgrade(edits, version);
}
QJsonObject overrideRecord(const QString &name, const QJsonObject &edits)
{
    QJsonObject record{{"name", name}, {"edits", edits}};
    if (const int version = lightsync::recordVersion(edits); version > 1)
        record.insert("version", version);
    return record;
}

bool createOverrides(const QString &path, const QJsonObject &record)
{
    // A removed or renamed game can leave a valid file behind after an
    // interrupted save. Never replace it, even between the check and rename.
    QTemporaryFile file(path + ".XXXXXX");
    const auto bytes = QJsonDocument(record).toJson(QJsonDocument::Compact);
    if (!QDir().mkpath(QFileInfo(path).path()) || !file.open() ||
        file.write(bytes) != bytes.size() || !file.flush())
        return false;
    const auto source = QFile::encodeName(file.fileName());
    if (::renameat2(AT_FDCWD, source.constData(), AT_FDCWD,
                    QFile::encodeName(path).constData(), RENAME_NOREPLACE) != 0)
        return false;
    file.setAutoRemove(false);
    return true;
}
}

std::optional<QJsonObject> readOverrides(const QString &directory, const QString &name,
                                         const QJsonObject &index)
{
    bool missing;
    const auto entry = object(pathFor(directory, name), missing);
    return decodeOverrides(entry, missing, name, index);
}
void discardOverrides(const QString &directory, const QString &name)
{
    if (!name.isEmpty() && name != "Desktop" && name != "Defaults")
        QFile::remove(pathFor(directory, name));
}
std::optional<QJsonObject> overrideDocument(const QString &directory, const QString &name)
{
    if (QFileInfo(directory + "/profiles").isSymLink()) return std::nullopt;
    bool missing;
    const auto entry = object(pathFor(directory, name), missing);
    if (missing) return QJsonObject{};
    if (!decodeOverrides(entry, false, name, {})) return std::nullopt;
    return entry;
}
bool discardOverrides(const QString &directory, const QString &name, const QJsonObject &expected)
{
    return !name.isEmpty() && name != "Desktop" && name != "Defaults" && !expected.isEmpty() &&
           overrideDocument(directory, name) == expected && QFile::remove(pathFor(directory, name));
}
bool writeOverrides(const QString &directory, const QString &name, const QJsonObject &edits)
{
    return write(pathFor(directory, name), overrideRecord(name, edits));
}

std::function<void()> stageOverrides(const QString &directory, const QJsonObject &index,
                                     const QString &name, const std::optional<QJsonObject> &expected,
                                     const QJsonObject &edits, const QJsonObject &creation)
{
    const auto path = pathFor(directory, name);
    if (QFileInfo(directory + "/profiles").isSymLink()) return {};
    bool missing;
    const auto previous = object(path, missing);
    if (expected ? decodeOverrides(previous, missing, name, index) != expected
                 : (!missing || index.value("profiles").toObject().contains(name)))
        return {};
    auto record = overrideRecord(name, edits);
    if (!creation.isEmpty()) record.insert("creation", creation);
    if (!(missing ? createOverrides(path, record) : write(path, record))) return {};
    return [path, previous, record] {
        bool absent;
        if (object(path, absent) != record) return;
        if (previous)
            write(path, *previous);
        else
            QFile::remove(path);
    };
}
} // namespace crosspoint
