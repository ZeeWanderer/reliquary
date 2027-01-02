module;
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>

module crosspoint.profiles;

namespace crosspoint
{
namespace
{
template <typename T>
void put(QJsonObject &index, const QString &key, const T &items)
{
    if (items.isEmpty())
        index.remove(key);
    else
        index[key] = items;
}

void replaceName(QJsonObject &index, const QString &key, const QString &from, const QString &to)
{
    auto entries = index.value(key).toArray();
    for (qsizetype i = entries.size(); i > 0; --i) {
        if (entries.at(i - 1) != from)
            continue;
        if (to.isEmpty())
            entries.removeAt(i - 1);
        else
            entries.replace(i - 1, to);
    }
    put(index, key, entries);
}
}

QString gameOwner(const QJsonObject &index, const QString &profile)
{
    return index.value("variantOf").toObject().value(profile).toString(profile);
}

QString selectedProfile(const QJsonObject &index, const QString &profile)
{
    const auto owner = gameOwner(index, profile);
    return index.value("selectedProfiles").toObject().value(owner).toString(owner);
}

bool disabledProfile(const QJsonObject &index, const QString &profile)
{
    return index.value("disabledProfiles").toArray().contains(profile);
}

bool setPin(QJsonObject &index, const QString &profile)
{
    if (profile.isEmpty()) {
        index.remove("pin");
        return true;
    }
    if (profile == "Defaults" || disabledProfile(index, profile) ||
        (profile != "Desktop" && !index.value("games").toObject().contains(profile)))
        return false;
    index.insert("pin", profile);
    return true;
}

bool validVariants(const QJsonObject &index)
{
    if (!index.contains("variantOf") && !index.contains("selectedProfiles") && !index.contains("disabledProfiles"))
        return true;
    if ((index.contains("variantOf") && !index.value("variantOf").isObject()) ||
        (index.contains("selectedProfiles") && !index.value("selectedProfiles").isObject()) ||
        (index.contains("disabledProfiles") && !index.value("disabledProfiles").isArray()))
        return false;
    const auto games = index.value("games").toObject();
    const auto aliases = index.value("alternateIds").toObject();
    const auto paused = index.value("paused").toArray();
    const auto members = index.value("variantOf").toObject();
    for (auto it = members.begin(); it != members.end(); ++it) {
        const auto child = it.key(), root = it.value().toString();
        if (root.isEmpty() || child.isEmpty() || !games.value(root).isString() || members.contains(root) ||
            games.value(child) != "" || aliases.contains(child) || paused.contains(child) ||
            root == "Desktop" || root == "Defaults" || child == "Desktop" || child == "Defaults")
            return false;
    }
    QSet<QString> disabled;
    for (const auto &value : index.value("disabledProfiles").toArray()) {
        const auto name = value.toString();
        if (!members.contains(name) || disabled.contains(name) || index.value("pin") == name)
            return false;
        disabled.insert(name);
    }
    const auto selected = index.value("selectedProfiles").toObject();
    for (auto it = selected.begin(); it != selected.end(); ++it) {
        const auto name = it.value().toString();
        if (members.value(name) != it.key() || disabled.contains(name))
            return false;
    }
    return true;
}

void renameVariant(QJsonObject &index, const QString &from, const QString &to)
{
    for (const auto key : {"variantOf", "selectedProfiles"}) {
        auto entries = index.value(key).toObject();
        for (const auto &name : entries.keys()) {
            const auto target = entries.value(name).toString();
            if (name == from || target == from) {
                entries.remove(name);
                if (!to.isEmpty())
                    entries.insert(name == from ? to : name, target == from ? to : target);
            }
        }
        put(index, key, entries);
    }
    replaceName(index, "disabledProfiles", from, to);
    for (const auto key : {"macroLibraries", "scriptLinks", "scriptAccess"}) {
        auto libraries = index.value(key).toObject();
        if (libraries.contains(from)) {
            const auto id = libraries.take(from);
            if (!to.isEmpty())
                libraries.insert(to, id);
            put(index, key, libraries);
        }
    }
}

bool changeVariant(QJsonObject &index, const QString &profile, const QString &action)
{
    auto games = index.value("games").toObject();
    if (!games.contains(profile))
        return false;
    const auto owner = gameOwner(index, profile);
    const auto current = selectedProfile(index, profile);
    auto selected = index.value("selectedProfiles").toObject();
    const bool disabled = disabledProfile(index, profile);
    if (action == "enable" && disabled) {
        replaceName(index, "disabledProfiles", profile, {});
    } else if (action == "disable" && !disabled && owner != profile) {
        auto entries = index.value("disabledProfiles").toArray();
        entries.append(profile);
        index.insert("disabledProfiles", entries);
        if (index.value("pin") == profile)
            index.remove("pin");
        if (current == profile)
            selected.remove(owner);
    } else if (action == "use" && !disabled) {
        if (profile == owner)
            selected.remove(owner);
        else
            selected.insert(owner, profile);
    } else if (action == "default" && !disabled && owner != profile) {
        // Transfer only matching metadata. Keep locks, pin, edit cursor,
        // per-game selection and all override files attached to their names.
        games.insert(profile, games.value(owner));
        games.insert(owner, "");
        index.insert("games", games);
        auto libraries = index.value("macroLibraries").toObject();
        if (libraries.contains(owner)) {
            libraries.insert(profile, libraries.take(owner));
            index.insert("macroLibraries", libraries);
        }
        auto aliases = index.value("alternateIds").toObject();
        if (aliases.contains(owner)) {
            aliases.insert(profile, aliases.take(owner));
            index.insert("alternateIds", aliases);
        }
        replaceName(index, "paused", owner, profile);
        auto members = index.value("variantOf").toObject();
        members.remove(profile);
        for (auto it = members.begin(); it != members.end(); ++it)
            if (it.value() == owner)
                it.value() = profile;
        members.insert(owner, profile);
        index.insert("variantOf", members);
        selected.remove(owner);
        if (current != profile)
            selected.insert(profile, current);
    } else {
        return false;
    }
    put(index, "selectedProfiles", selected);
    return true;
}

bool cycleVariant(QJsonObject &index, const QString &active)
{
    if (active.isEmpty() || active == "Defaults" || active == "Desktop" ||
        !index.value("games").toObject().value(active).isString() || !validVariants(index))
        return false;

    // A press queued before a profile switch must not advance the new game.
    const auto pin = index.value("pin");
    if (!pin.isUndefined() && !pin.isString())
        return false;
    const bool pinned = !pin.toString().isEmpty();
    if (pinned ? pin != active : selectedProfile(index, active) != active)
        return false;

    // Keep a stable order independent of the editor's current selection.
    const auto owner = gameOwner(index, active);
    QStringList choices{owner};
    const auto members = index.value("variantOf").toObject();
    for (const auto &name : members.keys())
        if (members.value(name) == owner && !disabledProfile(index, name))
            choices.append(name);
    const auto current = choices.indexOf(active);
    if (current < 0 || choices.size() < 2)
        return false;
    const auto &next = choices.at((current + 1) % choices.size());
    if (!changeVariant(index, next, "use"))
        return false;
    if (pinned)
        index.insert("pin", next);
    return true;
}
} // namespace crosspoint
