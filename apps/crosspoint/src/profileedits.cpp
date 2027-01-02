#include "desk.h"
#include <algorithm>
#include <QJsonObject>
#include <QJSValue>
#include <QScopeGuard>
#include <utility>
import crosspoint.devices;
import crosspoint.profiles;
import crosspoint.lightsync;
import crosspoint.effects;
import crosspoint.keycontrols;
import crosspoint.assignments;
import crosspoint.mousebuttons;

namespace
{
const QJsonObject &lightingDefaults()
{
    static const auto values = QJsonObject::fromVariantMap(crosspoint::factory()["values"].toMap());
    return values;
}

QVariant actionValue(const QVariant &value)
{
    return value.metaType() == QMetaType::fromType<QJSValue>() ? value.value<QJSValue>().toVariant() : value;
}
}

QVariantMap Desk::actionList() const
{
    // Build labels once when a browser opens. Typing in the search field
    // should not parse every shortcut on each keystroke.
    static const auto entries = [] {
        using namespace crosspoint::actions;
        QVariantList ordinary, shortcuts, plasma, sensitivity;
        for (const auto &raw : catalog()) {
            auto entry = raw.toMap();
            const auto group = entry.value("group").toString();
            if (group == "Shortcuts" || group == "Plasma") {
                entry.insert("label", label(entry.value("action")));
                (group == "Shortcuts" ? shortcuts : plasma).append(entry);
            } else {
                ordinary.append(entry);
            }
        }
        for (const auto &code : sensitivityChoices())
            sensitivity.append(QVariantMap{{"action", code}, {"title", label(code)}, {"group", "DPI"}});
        return QVariantMap{{"shortcuts", shortcuts}, {"plasma", plasma}, {"dpi", sensitivity}, {"ordinary", ordinary}};
    }();
    return entries;
}
QStringList Desk::quickActions(const QString &field) const { return crosspoint::actions::quickChoices(field); }
QString Desk::commandAction(const QString &keys) const { return crosspoint::actions::commandAction(keys); }
bool Desk::validAction(const QString &field, const QVariant &value) const
{
    return crosspoint::actions::valid(field, actionValue(value));
}
QString Desk::actionLabel(const QVariant &value) const { return crosspoint::actions::label(actionValue(value)); }
bool Desk::sameMacro(const QVariantMap &a, const QVariantMap &b) const
{
    return QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b);
}

// Each focused event contributes one action. The recorder tracks the
// modifier presses and releases separately, in the order Qt delivered them.
QString Desk::recordedKey(int key, int modifiers) const
{
    if (modifiers & (Qt::KeypadModifier | Qt::GroupSwitchModifier))
        return "?";
    static const QMap<int, QString> names{
        {Qt::Key_Control, "LCTRL"}, {Qt::Key_Shift, "LSHIFT"}, {Qt::Key_Alt, "LALT"},
        {Qt::Key_Meta, "LGUI"}, {Qt::Key_Super_L, "LGUI"}, {Qt::Key_Super_R, "LGUI"},
        {Qt::Key_CapsLock, "CAPSLOCK"}, {Qt::Key_ScrollLock, "SCROLLLOCK"}, {Qt::Key_Menu, "MENU"},
        {Qt::Key_Print, "PRINTSCREEN"}, {Qt::Key_Pause, "PAUSE"},
        {Qt::Key_Tab, "TAB"}, {Qt::Key_Backtab, "TAB"}, {Qt::Key_Return, "ENTER"},
        {Qt::Key_Backspace, "BACKSPACE"}, {Qt::Key_Space, "SPACEBAR"},
        {Qt::Key_Insert, "INSERT"}, {Qt::Key_Delete, "DELETE"}, {Qt::Key_Home, "HOME"},
        {Qt::Key_End, "END"}, {Qt::Key_PageUp, "PAGEUP"}, {Qt::Key_PageDown, "PAGEDOWN"},
        {Qt::Key_Left, "LEFT"}, {Qt::Key_Right, "RIGHT"}, {Qt::Key_Up, "UP"}, {Qt::Key_Down, "DOWN"},
        {Qt::Key_Minus, "MINUS"}, {Qt::Key_Equal, "EQUAL"}, {Qt::Key_BracketLeft, "LBRACKET"},
        {Qt::Key_BracketRight, "RBRACKET"}, {Qt::Key_Semicolon, "SEMICOLON"}, {Qt::Key_Apostrophe, "QUOTE"},
        {Qt::Key_Comma, "COMMA"}, {Qt::Key_Period, "PERIOD"}, {Qt::Key_Slash, "SLASH"},
        {Qt::Key_Backslash, "BACKSLASH"}, {Qt::Key_QuoteLeft, "TILDE"}
    };
    QString token;
    if ((key >= Qt::Key_A && key <= Qt::Key_Z) || (key >= Qt::Key_0 && key <= Qt::Key_9))
        token = QChar(key);
    else if (key >= Qt::Key_F1 && key <= Qt::Key_F12)
        token = "F" + QString::number(key - Qt::Key_F1 + 1);
    else
        token = names.value(key);
    if (token.isEmpty())
        return "?";
    return "key:" + token;
}

QVariantList Desk::panelCatalog() const
{
    return crosspoint::profilePanels();
}

QString Desk::panelFor(const QString &field) const
{
    return crosspoint::panelFor(field);
}

bool Desk::lockPanel(int index, const QString &unit, const QString &panel, bool lock)
{
    if (invalid || index < 0 || index >= names.size())
        return false;
    if (lock) {
        if (names[index].isEmpty() || unreadable.contains(names[index]))
            return false;
        const auto device = std::ranges::find_if(units, [&](const auto &item) {
            return item.toMap().value("uid") == unit;
        });
        if (device == units.end())
            return false;
        if (!std::ranges::any_of(device->toMap().value("profilePanels").toList(),
                [&](const auto &item) { return item.toMap().value("id") == panel; }))
            return false;
    }
    auto next = state;
    if (!crosspoint::setPanelOwner(next, unit, panel, lock ? names[index] : QString{}) || !save(next))
        return false;
    emit preferencesChanged();
    return true;
}

QStringList Desk::syncedFields(const QString &pattern) const
{
    return crosspoint::lightsync::fields(pattern);
}

QVariantMap Desk::syncLighting(int index, const QString &unit, const QStringList &selected,
                               const QVariantMap &expected)
{
    using namespace crosspoint;
    const auto reject = [](const QString &message) { return QVariantMap{{"error", message}}; };
    if (invalid || index < 0 || index >= names.size() || names[index] != expected.value("title").toString())
        return reject("Profile changed. Reopen Sync.");
    const auto current = editsFor(names[index]);
    const auto base = index ? editsFor(names.first()) : QVariantMap{};
    if (unreadable.contains(names[index]) || unreadable.contains(names.first()) ||
        QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(expected.value("edits").toMap()) ||
        QJsonObject::fromVariantMap(base) != QJsonObject::fromVariantMap(expected.value("base").toMap()))
        return reject("Settings changed. Reopen Sync.");
    auto edits = QJsonObject::fromVariantMap(current);
    const auto existing = lightsync::members(edits);
    const auto locks = state.value("locks").toObject();
    const auto owner = [&](const QString &id) {
        return index ? locks.value(id + "/lighting").toString() : QString{};
    };
    const auto available = [&](const QString &id) {
        return std::ranges::any_of(units, [&](const auto &item) {
            const auto d = item.toMap();
            return d.value("uid") == id && d.value("lightingSyncReady").toBool();
        });
    };
    const auto sourceLock = owner(unit);
    if (!sourceLock.isEmpty() && sourceLock != names[index])
        return reject("Edit the profile that owns Lighting to change its group.");
    if (index && expected.value("locks").toMap().value(unit + "/lighting").toString() != sourceLock)
        return reject("Lighting lock changed. Reopen Sync.");
    auto group = selected;
    if (group.removeDuplicates() || group.size() == 1 ||
        (group.isEmpty() ? !existing.contains(unit) : !group.contains(unit)))
        return reject("Select at least two keyboards or stop syncing.");
    // Keep existing offline members, but never extend a saved group's
    // lifetime across profiles by silently changing someone else's lock.
    for (const auto &id : group) {
        if (owner(id) != sourceLock)
            return reject("Use matching Lighting locks on the selected keyboards.");
        if ((id == unit || !existing.contains(id)) && !available(id))
            return reject("Reconnect the selected keyboards or remove them from the group.");
    }
    for (const auto &id : existing)
        if (!group.contains(id))
            edits.remove(id + "/syncLighting");
    if (!group.isEmpty()) {
        if (!lightsync::apply(edits, QJsonObject::fromVariantMap(base),
                lightingDefaults(), unit, group))
            return reject("Choose an available keyboard with a compatible effect.");
    }
    if (edits == QJsonObject::fromVariantMap(current))
        return {{"unchanged", true}};
    auto record = writeEdit(index, current, edits.toVariantMap(), EditSource::Group);
    return record.isEmpty() ? reject("Could not save the group. Review the profile and try again.") : record;
}

bool Desk::undoEdit(int index, const QVariantMap &before, const QVariantMap &after)
{
    return !writeEdit(index, before, after, EditSource::Undo).isEmpty();
}

// The editor supplies either the effective panel or the profile's own saved
// fields (Changes, Reset all and Undo). Route one gesture to one file. Never
// serialize the projected view, which would replace unrelated hidden edits.
QVariantMap Desk::storeEdit(int index, const QVariantMap &before, const QVariantMap &after, bool raw)
{
    return writeEdit(index, before, after, raw ? EditSource::Raw : EditSource::Panel);
}

QVariantMap Desk::writeEdit(int index, const QVariantMap &before, const QVariantMap &after, EditSource source)
{
    if (invalid || index < 0 || index >= names.size())
        return {};
    const auto from = QJsonObject::fromVariantMap(before);
    const auto to = QJsonObject::fromVariantMap(after);
    auto keys = from.keys() + to.keys();
    keys.removeDuplicates();
    QJsonObject previous, next;
    QString owner;
    std::optional<QVariantMap> shortcuts;
    for (const auto &key : keys) {
        if (from.value(key) == to.value(key))
            continue;
        const auto field = key.sliced(key.indexOf('/') + 1);
        if (field == "syncLighting" && to.contains(key) &&
            ((source == EditSource::Panel || source == EditSource::Raw) || !to.value(key).toBool()))
            return {};
        const auto group = crosspoint::panelFor(field);
        const auto target = source == EditSource::Panel ? crosspoint::editOwner(state, names[index], key) : names[index];
        const auto link = to.value(key).toObject();
        if (link["type"] == "macroLink" && (crosspoint::mousebuttons::rotation(field) ||
                !crosspoint::actions::fields(group == "buttons").contains(field) ||
                !validLink(target, link))) {
            failure = "Shared macro unavailable. Select a macro from this application's library.";
            emit errorChanged();
            return {};
        }
        if ((group == "buttons" || group == "assignments") && to.contains(key) &&
            link["type"] != "macroLink" && !crosspoint::actions::valid(field, to.value(key).toVariant())) {
            failure = "Invalid action. Choose a key or a supported shortcut.";
            emit errorChanged();
            return {};
        }
        if (link["type"] == "macro" && source != EditSource::Backup && !validMacroTargets(link)) {
            failure = "A launch shortcut is missing. Replace or remove its step.";
            emit errorChanged();
            return {};
        }
        if (to.value(key).toString().startsWith("launch:")) {
            if (!shortcuts)
                shortcuts = shortcutNames();
            if (!shortcuts->contains(to.value(key).toString())) {
                failure = "The shortcut no longer exists. Choose another launch target.";
                emit errorChanged();
                return {};
            }
        }
        if (field.startsWith("block:") && to.contains(key) &&
            (!to.value(key).isBool() || !crosspoint::gameMode::editable(field.sliced(6)))) {
            failure = "This key cannot be changed in Game Mode.";
            emit errorChanged();
            return {};
        }
        if (to.contains(key) && ((field == "sampler" && !crosspoint::validSampler(link)) ||
            (field == "screenBoost" && (to.value(key).toInt(-1) < 0 || to.value(key).toInt() > 100)) ||
            (field == "screenSmooth" && !to.value(key).isBool()))) {
            failure = "Invalid screen sampler settings. Check the regions and key assignments.";
            emit errorChanged();
            return {};
        }
        if (key.endsWith("/pattern") && to.contains(key) && !to.value(key).isString() &&
            !crosspoint::Keyframes::parse(to.value(key).toObject())) {
            failure = "Invalid animation. Check frame colors, transitions and duration.";
            emit errorChanged();
            return {};
        }
        if (key.endsWith("/dpi") && to.contains(key) && !crosspoint::validSensitivity(to.value(key).toObject())) {
            failure = "Invalid DPI stages. Choose up to five different speeds in steps of 50.";
            emit errorChanged();
            return {};
        }
        if (target.isEmpty() || (!owner.isEmpty() && owner != target) ||
            (index != 0 && target == names.first())) {
            failure = "This change spans profiles. Unlock the settings first.";
            emit errorChanged();
            return {};
        }
        owner = target;
        previous.insert(key, from.value(key));
        next.insert(key, to.value(key));
    }
    const auto destination = names.indexOf(owner);
    if (destination < 0)
        return {};
    auto edited = QJsonObject::fromVariantMap(editsFor(owner));
    if (unreadable.contains(owner))
        return {};
    const auto original = edited;
    for (const auto &key : keys) {
        if (from.value(key) == to.value(key))
            continue;
        if (edited.value(key) != from.value(key)) {
            failure = "These settings changed in another profile. Reopen the profile to refresh.";
            emit errorChanged();
            return {};
        }
        edited.insert(key, to.value(key)); // Undefined removes the override.
    }
    const auto proposed = edited;
    if (source == EditSource::Panel || source == EditSource::Raw) {
        using namespace crosspoint::lightsync;
        const auto group = members(original);
        // Membership changes and Undo arrive as complete deltas. A normal
        // gesture can edit one preset or clear multiple members at once.
        for (const auto &unit : group) {
            const auto prefix = unit + "/";
            const auto shared = fields(original.value(prefix + "pattern").toString());
            bool update = false, release = !edited.contains(prefix + "syncLighting");
            for (const auto &field : shared) {
                const auto key = prefix + field;
                if (!edited.contains(key))
                    release = true;
                if (edited.value(key) != original.value(key))
                    update = true;
            }
            if (!release && !update)
                continue;
            if (release || fields(edited.value(prefix + "pattern").toString()).isEmpty()) {
                detach(edited, unit);
                continue;
            }
            if (!edited.contains(prefix + "syncLighting"))
                continue;
            const auto base = destination ? editsFor(names.first()) : QVariantMap{};
            if (unreadable.contains(names.first()) || !crosspoint::lightsync::apply(
                    edited, QJsonObject::fromVariantMap(base),
                    lightingDefaults(), unit, members(edited)))
                return {};
            break;
        }
    }
    if (!crosspoint::lightsync::valid(edited)) {
        failure = "Inconsistent lighting group. Unlink the keyboards before editing.";
        emit errorChanged();
        return {};
    }
    const bool adjusted = edited != proposed;
    if (adjusted) {
        for (const auto &key : original.keys() + edited.keys()) {
            if (original.value(key) != edited.value(key)) {
                previous.insert(key, original.value(key));
                next.insert(key, edited.value(key));
            }
        }
    }
    if (!store(destination, edited.toVariantMap()))
        return {};
    return {{"owner", destination}, {"previous", previous.toVariantMap()}, {"next", next.toVariantMap()},
            {"refresh", adjusted}};
}

// Assemble the impact list on demand. Each member gets its own explicit
// binding, including disabled variants. Clearing it later stays local.
QVariantMap Desk::cyclePlan(int profile, const QString &key)
{
    const auto reject = [](const QString &reason) { return QVariantMap{{"error", reason}}; };
    if (invalid || profile <= desktop() || profile >= names.size())
        return reject("Choose a game with at least two enabled profiles under Variants.");
    // Capture only the reviewed slot while the planner reads each profile.
    // Labels and repair prompts must use those same values.
    QVariantMap bindings;
    const auto plan = crosspoint::planCycle(state, names[profile], key,
        [&](const QString &name) -> std::optional<QJsonObject> {
            if (!names.contains(name))
                return {};
            const auto edits = readProfile(name);
            if (!edits) {
                unreadable.insert(name);
                failure = "Cannot read saved overrides. Reopen after repair.";
                emit errorChanged();
                return {};
            }
            unreadable.remove(name);
            if (edits->contains(key))
                bindings.insert(name, edits->value(key).toVariant());
            return edits;
        });
    if (plan.members.isEmpty())
        return reject(plan.error);
    const auto inherited = bindings.value(names.first(), crosspoint::actions::fallback(key.section('/', 1)));
    QVariantList parts;
    std::optional<QVariantMap> shortcuts;
    for (const auto &name : plan.members) {
        const int index = names.indexOf(name);
        const bool disabled = crosspoint::disabledProfile(state, name);
        const auto value = bindings.value(name, inherited);
        QVariantMap previous;
        if (bindings.contains(name))
            previous.insert(key, value);
        const QVariantMap next{{key, "profileCycle"}};
        auto label = actionLabel(value);
        if (value.toString().startsWith("launch:")) {
            if (!shortcuts)
                shortcuts = shortcutNames();
            label = shortcuts->value(value.toString()).toString();
            if (label.isEmpty())
                return reject("Repair the missing shortcut in " + name + " first.");
        }
        const auto link = value.toMap();
        if (link.value("type") == "macroLink") {
            const auto source = bindings.contains(name) ? name : names.first();
            const auto library = crosspoint::macroLibrary(state, source);
            const auto data = macroEntries(library);
            if (library.isEmpty() || !data || link.value("library") != library ||
                !data->contains(link.value("id").toString()))
                return reject("Repair the missing macro in " + name + " first.");
            label = data->value(link.value("id").toString()).toObject().value("name").toString();
        }
        parts.append(QVariantMap{{"owner", index}, {"previous", previous}, {"next", next},
                                 {"title", name}, {"label", label}, {"disabled", disabled}});
    }
    return {{"owner", profile}, {"game", plan.game}, {"field", key}, {"parts", parts},
            {"error", plan.error}, {"changed", plan.changed}, {"enabled", plan.enabled}};
}

bool Desk::applyCycle(const QVariantMap &plan, bool undo)
{
    const int profile = plan.value("owner", -1).toInt();
    const auto key = plan.value("field").toString();
    const auto field = key.section('/', 1);
    if (profile <= desktop() || profile >= names.size() || !plan.value("error").toString().isEmpty() ||
        !crosspoint::actions::valid(field, "profileCycle"))
        return false;
    const auto parts = plan.value("parts").toList();
    if (parts.isEmpty() || (!undo && QJsonObject::fromVariantMap(plan) != QJsonObject::fromVariantMap(cyclePlan(profile, key))))
        return false;
    QList<QVariantMap> written;
    const auto from = undo ? "next" : "previous";
    const auto to = undo ? "previous" : "next";
    auto restore = qScopeGuard([&] {
        for (const auto &part : std::as_const(written))
            storeEdit(part.value("owner").toInt(), part.value(to).toMap(), part.value(from).toMap(), true);
    });
    for (const auto &item : parts) {
        const auto part = item.toMap();
        const int owner = part.value("owner", -1).toInt();
        const auto before = part.value(from).toMap(), after = part.value(to).toMap();
        if (before == after)
            continue;
        if (owner <= desktop() || owner >= names.size() || names[owner] != part.value("title") ||
            (!before.isEmpty() && before.keys() != QStringList{key}) ||
            (!after.isEmpty() && after.keys() != QStringList{key}) ||
            storeEdit(owner, before, after, true).isEmpty())
            return false;
        written.append(part);
    }
    restore.dismiss();
    return !written.isEmpty();
}
