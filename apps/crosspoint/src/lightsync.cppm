module;
#include <QByteArray>
#include <QJsonObject>
#include <QStringList>

export module crosspoint.lightsync;
import crosspoint.typing;

export namespace crosspoint::lightsync
{
inline constexpr int currentVersion = 4;

// Leave unrelated sparse records byte-compatible with batch Undo. A single
// saved Reactive low color must never seed Fixed again after an explicit reset.
inline int recordVersion(const QJsonObject &edits)
{
    int version = 1;
    for (auto it = edits.begin(); it != edits.end(); ++it) {
        const auto field = it.key().section('/', 1);
        if (field == "vizFixed" || field == "vizLow")
            return currentVersion;
        if (typing::setting(field))
            version = 3;
        else if (version < 2 && field == "reverse")
            version = 2;
    }
    return version;
}

// Split only explicit overrides on legacy reads. Never copy the resolved
// parent, or a reset would stop following Defaults on the next restart.
inline QJsonObject upgrade(const QJsonObject &old, int version = 1)
{
    if (version >= currentVersion)
        return old;
    auto edits = old;
    for (auto it = old.begin(); it != old.end(); ++it) {
        const auto slash = it.key().indexOf('/');
        if (slash < 1)
            continue;
        const auto field = it.key().sliced(slash + 1);
        const auto add = [&](const QString &name, const QJsonValue &value) {
            const auto key = it.key().first(slash + 1) + name;
            if (!old.contains(key))
                edits.insert(key, value);
        };
        if (field == "vizLow")
            add("vizFixed", it.value());
        if (version >= 3)
            continue;
        if (version == 1 && field == "reverse" && it.value().isBool())
            add("waveDirection", it.value().toBool() ? "left" : "right");
        else if (field == typing::echo.rest)
            add(typing::ripple.rest, it.value());
        else if (field == typing::echo.press)
            add(typing::ripple.press, it.value());
        else if (field == typing::echo.fade)
            add(typing::ripple.fade, it.value());
    }
    return edits;
}

// A profile has at most one sync group. Materialize the active preset in
// each member so unplugging the original unit never loses the settings.
// Keep everything outside that preset (including dormant colors) local.
inline QStringList fields(const QString &pattern)
{
    if (pattern == "fixed")
        return {"pattern", "baseColor"};
    if (pattern == "off")
        return {"pattern"};
    if (pattern == "breathe")
        return {"pattern", "baseColor", "period"};
    if (pattern == "wave")
        return {"pattern", "period", "saturation", "waveDirection"};
    if (pattern == "cycle")
        return {"pattern", "period", "saturation", "reverse"};
    if (pattern == "dual" || pattern == "scanner")
        return {"pattern", "period", "baseColor", "patternColor"};
    return {};
}

inline QStringList members(const QJsonObject &profile)
{
    QStringList result;
    for (auto it = profile.begin(); it != profile.end(); ++it) {
        if (it.key().endsWith("/syncLighting") && it.value().toBool())
            result.append(it.key().section('/', 0, 0));
    }
    return result;
}

inline bool valid(const QJsonObject &profile)
{
    const auto group = members(profile);
    if (group.isEmpty())
        return true;
    const auto prefix = group.first() + "/";
    const auto names = fields(profile.value(prefix + "pattern").toString());
    if (group.size() < 2 || names.isEmpty())
        return false;
    for (const auto &id : group) {
        const auto bytes = id.toLatin1();
        if (bytes.size() != 24 || QByteArray::fromHex(bytes).toHex() != bytes)
            return false;
    }
    for (const auto &name : names) {
        const auto value = profile.value(prefix + name);
        if (value.isUndefined())
            return false;
        for (const auto &id : group)
            if (profile.value(id + "/" + name) != value)
                return false;
    }
    return true;
}

inline void detach(QJsonObject &profile, const QString &unit)
{
    profile.remove(unit + "/syncLighting");
    const auto group = members(profile);
    if (group.size() == 1)
        profile.remove(group.first() + "/syncLighting");
}

// One atomic profile write holds the membership and all changed values.
// Read the initiating unit before replacing each active parameter.
inline bool apply(QJsonObject &profile, const QJsonObject &defaults, const QJsonObject &factory,
                  const QString &unit, const QStringList &group)
{
    const auto prefix = unit + "/";
    const auto value = [&](const QString &field) {
        const auto key = prefix + field;
        return profile.contains(key) ? profile.value(key) :
               defaults.contains(key) ? defaults.value(key) : factory.value(field);
    };
    const auto names = fields(value("pattern").toString());
    if (names.isEmpty() || group.size() < 2 || !group.contains(unit))
        return false;
    for (const auto &id : group) {
        profile.insert(id + "/syncLighting", true);
        for (const auto &name : names)
            profile.insert(id + "/" + name, value(name));
    }
    return valid(profile);
}
}
