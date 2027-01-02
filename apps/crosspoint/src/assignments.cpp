module;
#include <algorithm>
#include <bit>
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QStringList>
#include <QStringView>
#include <QUuid>
#include <QVariantMap>
#include <linux/input-event-codes.h>
#include <optional>
#include <functional>

module crosspoint.assignments;
import crosspoint.effects;
import crosspoint.mousebuttons;
import crosspoint.scriptkeys;

namespace crosspoint::actions
{
namespace
{
struct Action {
    QString title, group;
    int code = 0;
    Wheel wheel = Wheel::None;
    Audio audio = Audio::None;
};
const QMap<QString, Action> &library()
{
    static const auto result = [] {
        QMap<QString, Action> all{
            {"media:play", {"Play / pause", "Media", KEY_PLAYPAUSE}},
            {"media:next", {"Next track", "Media", KEY_NEXTSONG}},
            {"media:previous", {"Previous track", "Media", KEY_PREVIOUSSONG}},
            {"media:stop", {"Stop playback", "Media", KEY_STOPCD}},
            {"media:mute", {"Mute audio", "Media", KEY_MUTE}},
            {"media:mic", {"Mute microphone", "Media", KEY_MICMUTE}},
            {"media:louder", {"Volume up", "Media", KEY_VOLUMEUP}},
            {"media:quieter", {"Volume down", "Media", KEY_VOLUMEDOWN}},
            {"mouse:left", {"Left click", "Mouse", BTN_LEFT}},
            {"mouse:double", {"Double-click", "Mouse"}},
            {"mouse:right", {"Right click", "Mouse", BTN_RIGHT}},
            {"mouse:middle", {"Middle click", "Mouse", BTN_MIDDLE}},
            {"mouse:back", {"Back", "Mouse", BTN_SIDE}},
            {"mouse:forward", {"Forward", "Mouse", BTN_EXTRA}},
            {"wheel:up", {"Scroll up", "Mouse", 0, Wheel::Up}},
            {"wheel:down", {"Scroll down", "Mouse", 0, Wheel::Down}},
            {"wheel:left", {"Scroll left", "Mouse", 0, Wheel::Left}},
            {"wheel:right", {"Scroll right", "Mouse", 0, Wheel::Right}},
            {"audio:output", {"Cycle audio output", "System", 0, Wheel::None, Audio::Output}},
            {"audio:input", {"Cycle audio input", "System", 0, Wheel::None, Audio::Input}},
        };
        for (const auto &key : keyboard()) {
            const auto name = QString::fromLatin1(key.name);
            if (key.input != KEY_FN)
                all.insert("key:" + name, {name, "Keys", key.input});
        }
        for (const auto &key : scripts::extraKeys) {
            const auto name = QString::fromLatin1(key.name);
            all.insert("key:" + name, {name, "Keys", key.code});
        }
        return all;
    }();
    return result;
}
const QStringList modifiers{"Ctrl", "Alt", "Shift", "Super"};
constexpr int codes[]{KEY_LEFTCTRL, KEY_LEFTALT, KEY_LEFTSHIFT, KEY_LEFTMETA};
struct Preset {
    const char *code;
    const char *name;
};
constexpr Preset sensitivity[] = {
    {"shift", "DPI Shift"}, {"down", "DPI −"}, {"up", "DPI +"},
    {"cycle", "Cycle DPI"}, {"default", "Default DPI"}, {"goToShift", "Go to Shift DPI"}
};

const char *sensitivityName(const QString &action)
{
    for (auto preset : sensitivity)
        if (action == QLatin1StringView(preset.code)) return preset.name;
    return nullptr;
}

constexpr QStringView launchPrefix = u"launch:";

bool modifier(int code)
{
    return code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL || code == KEY_LEFTSHIFT ||
           code == KEY_RIGHTSHIFT || code == KEY_LEFTALT || code == KEY_RIGHTALT ||
           code == KEY_LEFTMETA || code == KEY_RIGHTMETA;
}

bool validShortcutId(const QString &id)
{
    if (id.size() != 36)
        return false;
    const QUuid uuid(id);
    return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id;
}

std::optional<Binding> parse(const QString &action, QString *description = nullptr)
{
    if (action.startsWith("chord:")) {
        if (action.size() > 96) return {};
        const auto keys = action.sliced(6).split('+');
        if (keys.size() < 2 || keys.size() > 5) return {};
        Binding result;
        for (const auto &name : keys) {
            const auto it = library().constFind("key:" + name);
            if (it == library().cend() || !it->code || result.codes.contains(it->code)) return {};
            result.codes.append(it->code);
        }
        if (!validChord(result.codes)) return {};
        if (description) *description = keys.join('+');
        return result;
    }
    if (action.isEmpty() || action.size() > 52)
        return {};
    auto remaining = action;
    Binding result;
    QString prefix;
    for (int i = 0; i < modifiers.size(); ++i) {
        const auto token = modifiers[i] + '+';
        if (remaining.startsWith(token)) {
            prefix += token;
            result.codes.append(codes[i]);
            remaining.remove(0, token.size());
        }
    }
    const auto it = library().constFind(remaining);
    if (it == library().cend() || (!prefix.isEmpty() && it->group != "Keys") ||
        result.codes.contains(it->code))
        return {};
    if (it->code)
        result.codes.append(it->code);
    result.wheel = it->wheel;
    result.audio = it->audio;
    result.tap = it->group == "Media";
    // Keep the two pulses together even in a macro with a fixed delay.
    // The dispatcher already cancels pending steps when the source retires.
    if (remaining == "mouse:double")
        result.macro = Macro{Mode::Once, {Step{{BTN_LEFT}, 0, 25}, Step{{BTN_LEFT}, 0, 0}}};
    if (description)
        *description = prefix + it->title;
    return result;
}

MacroInput tap(const Binding &binding)
{
    if (binding.macro)
        return {int(binding.macro->press.size()), 0};
    return {1, binding.tap || binding.wheel != Wheel::None ? 0 : 50};
}
}

std::optional<MacroInput> macroInput(const QString &action)
{
    // Only ordinary input events can be inserted through the command
    // catalog. Text, waits and launch references have their own editors.
    const auto binding = parse(action);
    if (!binding || binding->audio != Audio::None) return {};
    return tap(*binding);
}

bool validChord(const QList<int> &codes)
{
    // Hold modifiers first. Multiple simultaneous actions must all be
    // keyboard keys. Pointer buttons and media controls remain individual.
    static const auto keys = [] {
        QList<int> result;
        for (const auto &entry : library())
            if (entry.group == "Keys") result.append(entry.code);
        return result;
    }();
    int firstAction = 0;
    for (int code : codes) {
        if (code <= 0 || !outputCodes().contains(code) || codes.count(code) != 1) return false;
        if (firstAction) {
            if (codes.size() > 5 || modifier(code) || !keys.contains(firstAction) || !keys.contains(code))
                return false;
        } else if (!modifier(code)) {
            firstAction = code;
        }
    }
    return true;
}

bool commandKey(const QString &name)
{
    return library().contains("key:" + name);
}

QString commandAction(const QString &keys)
{
    if (keys.isEmpty() || keys.size() > 90) return {};
    auto parts = keys.split('+');
    // Keep the established shortcut spelling for ordinary left modifiers.
    // Catalogs can list a modifier last. Press modifiers first while
    // preserving handedness and the order of simultaneous ordinary keys.
    if (parts.size() > 5) return {};
    std::stable_partition(parts.begin(), parts.end(), [](const QString &name) {
        return modifier(library().value("key:" + name).code);
    });
    const auto ordered = parts.join('+');
    QString prefix;
    static const QStringList left{"LCTRL", "LALT", "LSHIFT", "LGUI"};
    for (int i = 0; i < left.size() && parts.size() > 1; ++i) {
        if (parts.first() == left[i]) {
            prefix += modifiers[i] + '+';
            parts.removeFirst();
        }
    }
    const auto action = parts.size() == 1 ? prefix + "key:" + parts.first() : "chord:" + ordered;
    return parse(action) ? action : QString{};
}

const QList<int> &outputCodes()
{
    static const auto result = [] {
        QList<int> selected;
        for (const auto &item : library())
            if (item.code)
                selected.append(item.code);
        return selected;
    }();
    return result;
}
QVariantList catalog()
{
    QVariantList items;
    const auto add = [&](const QString &action, const Action &item) {
        items.append(QVariantMap{{"action", action}, {"title", item.title}, {"group", item.group}});
    };
    // Named presets insert the same editable chords as individual keys.
    // They have no special execution path or device permission.
    static constexpr Preset shortcuts[] = {
        {"Ctrl+key:C", "Copy"}, {"Ctrl+key:X", "Cut"}, {"Ctrl+key:V", "Paste"},
        {"Ctrl+key:Z", "Undo"}, {"Ctrl+Shift+key:Z", "Redo"}, {"Ctrl+key:S", "Save"},
        {"Ctrl+key:A", "Select all"}, {"Ctrl+key:F", "Find"}, {"Ctrl+key:N", "New"},
        {"Ctrl+key:O", "Open"}, {"Ctrl+key:T", "New tab"}, {"Ctrl+key:W", "Close tab"},
        {"Ctrl+key:TAB", "Next tab"}, {"Ctrl+Shift+key:TAB", "Previous tab"},
        {"Ctrl+key:EQUAL", "Zoom in"}, {"Ctrl+key:MINUS", "Zoom out"},
        {"Ctrl+key:0", "Reset zoom"}, {"Alt+key:LEFT", "Go back"}, {"Alt+key:RIGHT", "Go forward"}
    };
    static constexpr Preset plasma[] = {
        {"Alt+key:TAB", "Switch windows"}, {"Alt+key:F4", "Close window"},
        {"Super+key:W", "Overview"}, {"Super+key:D", "Show desktop"},
        {"Super+key:E", "File manager"}, {"Alt+key:SPACEBAR", "KRunner"},
        {"Super+key:L", "Lock screen"}
    };
    for (const auto &preset : shortcuts) add(preset.code, {preset.name, "Shortcuts"});
    for (const auto &preset : plasma) add(preset.code, {preset.name, "Plasma"});
    // Pair opposite directions and keep scroll searches ahead of Scroll Lock.
    for (const QString action : {"wheel:up", "wheel:down", "wheel:left", "wheel:right"})
        add(action, library().value(action));
    for (auto it = library().cbegin(); it != library().cend(); ++it)
        if (it->wheel == Wheel::None)
            add(it.key(), *it);
    return items;
}
QStringList sensitivityChoices()
{
    QStringList result;
    for (const auto &preset : sensitivity) result.append(QString::fromLatin1(preset.code));
    return result;
}

QStringList quickChoices(const QString &field)
{
    const auto *control = mousebuttons::find(field);
    if (!control) return {};
    if (control->rotation())
        return {"native", "off", "media:louder", "media:quieter",
                "wheel:up", "wheel:down", "wheel:left", "wheel:right"};
    auto choices = sensitivityChoices() + QStringList{"off", "native"};
    if (!choices.contains(QLatin1StringView(control->fallback))) choices.append(control->fallback);
    return choices;
}

QStringList specials(bool mouse, bool shifted)
{
    static const QStringList primary{"off", "layer", "battery"};
    static const QStringList secondary{"off", "base", "battery"};
    if (!mouse)
        return shifted ? secondary : primary;
    static const QStringList buttons = primary + QStringList{"native"} + sensitivityChoices();
    static const QStringList shiftedButtons = secondary + sensitivityChoices();
    return shifted ? shiftedButtons : buttons;
}
QString shortcutId(const QString &code)
{
    if (code.size() != launchPrefix.size() + 36 || !code.startsWith(launchPrefix))
        return {};
    const auto id = code.sliced(launchPrefix.size());
    return validShortcutId(id) ? id : QString{};
}
QString label(const QVariant &value)
{
    if (value.typeId() == QMetaType::QVariantMap) {
        const auto item = value.toMap();
        return item.value("type") == "macro" ? item.value("name").toString() : QStringLiteral("Unknown action");
    }
    const auto action = value.toString();
    if (action == "wait") return "Delay";
    if (action == "text") return "Text & Emojis";
    if (const auto *name = sensitivityName(action)) return QString::fromUtf8(name);
    if (action == "profileCycle") return "Profile Cycle";
    if (action == "battery") return "Battery level";
    if (!shortcutId(action).isEmpty()) return "Launch shortcut";
    if (action == "script") return "Profile script";
    if (action == "off") return "Disabled";
    if (action == "native") return "Pass through";
    if (action == "layer") return "G-Shift";
    if (action == "base") return "Use primary";
    QString text;
    return parse(action, &text) ? text : QStringLiteral("Unknown action");
}
QStringList fields(bool mouse)
{
    if (mouse) {
        static const auto slotsByLayer = [] {
            auto names = mousebuttons::fields();
            const auto primary = names;
            for (const auto &name : primary)
                names.append(QStringLiteral("layer:") + name);
            return names;
        }();
        return slotsByLayer;
    }
    static const auto row = [] {
        QStringList names;
        for (int i = 1; i <= 12; ++i)
            names.append("assign:F" + QString::number(i));
        for (int i = 1; i <= 12; ++i)
            names.append("layer:F" + QString::number(i));
        return names;
    }();
    return row;
}
static bool hasStep(const Macro &macro, auto matches)
{
    for (const auto *section : {&macro.press, &macro.hold, &macro.release})
        for (const auto &step : *section)
            if (matches(step))
                return true;
    return false;
}
bool usesText(const Macro &macro)
{
    return hasStep(macro, [](const Step &step) { return !step.text.isEmpty(); });
}
bool usesLaunch(const Macro &macro)
{
    return hasStep(macro, [](const Step &step) { return !step.shortcut.isEmpty(); });
}

bool validEdges(const Macro &macro, QString *problem)
{
    if (macro.mode != Mode::Sequence && (!macro.hold.isEmpty() || !macro.release.isEmpty()))
        return false;
    QMap<int, QString> held;
    const auto fail = [&](const QString &reason) {
        if (problem)
            *problem = reason;
        return false;
    };
    // A loop cannot release keys from the press lane or leave any
    // additional keys held when the next pass starts.
    const auto check = [&](const QList<Step> &steps, bool loop) {
        const auto inherited = held;
        for (const Step &step : steps) {
            const bool shortcut = !step.shortcut.isEmpty();
            if (shortcut || step.repeatExternal) {
                if (!shortcut || step.hold || !step.codes.isEmpty() || step.wheel != Wheel::None ||
                    step.actuation != Actuation::Tap || !step.text.isEmpty() ||
                    !validShortcutId(step.shortcut))
                    return false;
                if (!held.isEmpty())
                    return fail(QStringLiteral("Release %1 before launching a shortcut.").arg(held.first()));
                continue;
            }
            if (!step.text.isEmpty()) {
                if (step.hold || step.actuation != Actuation::Tap || step.wheel != Wheel::None || !step.codes.isEmpty())
                    return false;
                if (step.text.size() > 4096)
                    return fail(QStringLiteral("Limit each text step to 4,096 UTF-16 code units."));
                if (!step.text.isValidUtf16() || step.text.contains(u'\0') || step.text.contains(u'\r'))
                    return fail(QStringLiteral("Use valid Unicode without NUL or carriage returns."));
                if (!held.isEmpty())
                    return fail(QStringLiteral("Release %1 before sending text.").arg(held.first()));
                continue;
            }
            if (step.actuation == Actuation::Tap) {
                for (int code : step.codes)
                    if (held.contains(code))
                        return fail(QStringLiteral("Release %1 before using it in a tap or shortcut.").arg(held.value(code)));
                continue;
            }
            if (step.hold || step.wheel != Wheel::None || step.codes.size() != 1)
                return false;
            static const auto names = [] {
                QMap<int, QString> labels;
                for (const auto &action : library())
                    if (action.code && action.group != "Media")
                        labels.insert(action.code, action.title);
                return labels;
            }();
            const int code = step.codes.first();
            if (!names.contains(code))
                return false;
            if (step.actuation == Actuation::Down) {
                if (held.contains(code))
                    return fail(QStringLiteral("%1 is already down. Move its release before the next press.").arg(names.value(code)));
                held.insert(code, names.value(code));
            } else if (step.actuation == Actuation::Up) {
                if (!held.contains(code))
                    return fail(QStringLiteral("Add a Down step for %1 before its Up step.").arg(names.value(code)));
                if (loop && inherited.contains(code))
                    return fail(QStringLiteral("Move %1 up to On release. While held repeats.").arg(names.value(code)));
                held.remove(code);
            } else {
                return false;
            }
        }
        return !loop || held == inherited || fail(QStringLiteral("Pair each Down in a repeating section with an Up in that section."));
    };
    if (!check(macro.press, macro.mode == Mode::Repeat || macro.mode == Mode::Toggle) ||
        !check(macro.hold, true) || !check(macro.release, false))
        return false;
    return held.isEmpty() || fail(QStringLiteral("Add an Up step for %1 before the macro ends.").arg(held.first()));
}

std::optional<Macro> macro(const QJsonObject &data, QString *problem)
{
    const auto name = data["name"].toString();
    const int delay = data["delay"].toInt(-1);
    if (data.contains("color")) {
        const auto rgb = data["color"].toString().toLatin1();
        if (rgb.size() != 7 || !rgb.startsWith('#') || QByteArray::fromHex(rgb.mid(1)).toHex() != rgb.mid(1))
            return {};
    }
    if (data.size() != (data.contains("color") ? 8 : 7) || data["type"] != "macro" || name.isEmpty() || name.size() > 64 ||
        name != name.trimmed() || name.contains('\n') || name.contains('\r') ||
        (delay && (delay < 25 || delay > maxMacroTime)))
        return {};
    Macro result;
    const auto mode = data["mode"].toString();
    if (mode == "repeat") result.mode = Mode::Repeat;
    else if (mode == "toggle") result.mode = Mode::Toggle;
    else if (mode == "sequence") result.mode = Mode::Sequence;
    else if (mode != "once") return {};

    int count = 0;
    bool sends = false;
    const auto load = [&](const QString &part, QList<Step> &dest, bool loops) {
        if (!data[part].isArray())
            return false;
        const auto entries = data[part].toArray();
        if (entries.size() > maxMacroSteps - count)
            return false;
        qint64 duration = 0;
        qsizetype index = 0;
        for (const auto &entry : entries) {
            ++index;
            const auto row = entry.toObject();
            const auto code = row["action"].toString();
            const auto shortcut = shortcutId(code);
            const int hold = row["hold"].toInt(-1), pause = row["pause"].toInt(-1);
            const bool grouped = row.contains("ticks");
            const bool edge = row.contains("edge");
            const bool repeatLaunch = row.contains("repeatLaunch");
            const int ticks = grouped ? row["ticks"].toInt(-1) : 1;
            if ((repeatLaunch && (shortcut.isEmpty() || !row["repeatLaunch"].toBool())) ||
                (edge && grouped) || row.size() != (grouped || edge || repeatLaunch || code == "text" ? 4 : 3) ||
                hold < 0 || hold > maxMacroTime || pause < 0 || pause > maxMacroTime ||
                ticks < 1 || ticks > maxMacroSteps - count)
                return false;
            count += ticks;
            const bool last = index == entries.size();
            const bool entersHold = last && part == "press" && !data["hold"].toArray().isEmpty();
            const int gap = macroGap(delay, pause, last, loops, entersHold);
            if (code == "wait") {
                if (grouped || edge || delay || pause || !hold)
                    return false;
                dest.append(Step{{}, hold, 0});
            } else if (!shortcut.isEmpty()) {
                if (grouped || edge || hold)
                    return false;
                dest.append(Step{{}, 0, gap, Wheel::None, Actuation::Tap, {}, shortcut, repeatLaunch});
                sends = true;
            } else if (code == "text") {
                if (grouped || edge || hold || !row["text"].isString())
                    return false;
                const auto text = row["text"].toString();
                if (text.isEmpty()) {
                    if (problem)
                        *problem = QStringLiteral("Enter text or remove the empty text step.");
                    return false;
                }
                dest.append(Step{{}, 0, gap, Wheel::None, Actuation::Tap, text});
                sends = true;
            } else {
                const auto binding = parse(code);
                if (!binding || binding->audio != Audio::None || (grouped && binding->wheel == Wheel::None))
                    return false;
                if (binding->macro) {
                    auto steps = binding->macro->press;
                    count += tap(*binding).cost - 1;
                    if (edge || hold || count > maxMacroSteps)
                        return false;
                    steps.last().pause = gap;
                    for (const auto &step : steps)
                        duration += step.hold + step.pause;
                    dest += steps;
                    sends = true;
                    continue;
                }
                auto actuation = Actuation::Tap;
                if (edge) {
                    if (binding->tap || binding->wheel != Wheel::None || binding->codes.size() != 1)
                        return false;
                    if (row["edge"] == "down") actuation = Actuation::Down;
                    else if (row["edge"] == "up") actuation = Actuation::Up;
                    else return false;
                }
                const bool instant = edge || tap(*binding).hold == 0;
                if (instant != (hold == 0))
                    return false;
                sends = true;
                // A wheel block is shorthand for individual pulses. Keep
                // the custom trailing gap separate from the internal gaps.
                for (int i = 1; i < ticks; ++i) {
                    const int spacing = delay ? delay : 25;
                    dest.append(Step{{}, 0, spacing, binding->wheel});
                    duration += spacing;
                }
                dest.append(Step{binding->codes, instant ? 0 : (delay ? delay : hold), gap, binding->wheel, actuation});
            }
            duration += dest.last().hold + dest.last().pause + textUnitMs * dest.last().text.size();
        }
        return !loops || dest.isEmpty() || duration >= 25;
    };
    const bool sequence = result.mode == Mode::Sequence;
    if (!load("press", result.press, result.mode == Mode::Repeat || result.mode == Mode::Toggle) ||
        !load("hold", result.hold, sequence) || !load("release", result.release, false) ||
        !sends || !validEdges(result, problem))
        return {};
    return result;
}
bool valid(const QString &field, const QVariant &value)
{
    if (reviewable(field, value))
        return true;
    if (mousebuttons::rotation(field)) return false;
    if (!mousebuttons::binding(field) && !fields(false).contains(field))
        return false;
    if (value.typeId() == QMetaType::QVariantMap)
        return macro(QJsonObject::fromVariantMap(value.toMap())).has_value();
    if (value.typeId() != QMetaType::QString)
        return false;
    const auto action = value.toString();
    return action == "script" || action == "profileCycle" || !shortcutId(action).isEmpty();
}
QString shiftField(bool mouse)
{
    return mouse ? QStringLiteral("sharedButtonShift") : QStringLiteral("sharedKeyShift");
}
bool reviewable(const QString &field, const QVariant &value)
{
    if (field == shiftField(false) || field == shiftField(true))
        return value.typeId() == QMetaType::Bool;
    if (value.typeId() != QMetaType::QString)
        return false;
    const bool mouse = mousebuttons::binding(field) != nullptr;
    if (!mouse && !fields(false).contains(field))
        return false;
    const auto action = value.toString();
    if (mousebuttons::rotation(field)) {
        if (action == "off" || action == (field.startsWith("layer:") ? "base" : "native")) return true;
        const auto parsed = parse(action);
        return parsed && parsed->audio == Audio::None;
    }
    return specials(mouse, field.startsWith("layer:")).contains(action) || parse(action).has_value();
}
bool reviewableTransition(const QVariantMap &before, const QVariantMap &after, bool mouse)
{
    const auto names = fields(mouse);
    const auto shared = shiftField(mouse);
    if (!reviewable(shared, before.value(shared, false)) || !reviewable(shared, after.value(shared, false)))
        return false;
    const auto selectors = [&](const QVariantMap &values) {
        QStringList sources;
        for (const auto &field : names)
            if (!field.startsWith("layer:") && values.value(field) == "layer")
                sources.append(field);
        return sources;
    };
    auto oldSources = selectors(before), newSources = selectors(after);
    // Moving a selector clears its predecessor in the same edit. Keep
    // legacy multi-selector maps intact so undo can pass the same check.
    if ((oldSources.size() > 1 || newSources.size() > 1) && newSources != oldSources)
        return false;
    if (before.value(shared).toBool()) oldSources.append(shared);
    if (after.value(shared).toBool()) newSources.append(shared);

    const auto local = [](const QString &field, const QVariant &value) {
        return (value.typeId() == QMetaType::QString && value == "profileCycle" && !mousebuttons::rotation(field)) ||
               reviewable(field, value);
    };
    for (const auto &field : names) {
        const auto from = before.value(field, fallback(field));
        const auto to = after.value(field, fallback(field));
        if ((from.typeId() != to.typeId() || from != to) && (!local(field, from) || !local(field, to)))
            return false;
        if (!field.startsWith("layer:")) continue;
        const auto primary = mouse ? field.sliced(6) : "assign:" + field.sliced(6);
        const auto first = before.value(primary, fallback(primary));
        const auto last = after.value(primary, fallback(primary));
        if (local(field, from) && local(primary, first)) continue;

        // Changing a selector can expose a dormant action. Conversely,
        // removing an override can route a shifted press to a sensitive
        // primary. Preserve the exact set of gestures in both cases.
        const auto overrides = [&](const QVariant &binding, const QVariant &layer, const QStringList &sources) {
            return mousebuttons::allowsLayer(binding, primary) && layer != "base" ? sources : QStringList{};
        };
        if (overrides(first, from, oldSources) != overrides(last, to, newSources))
            return false;
    }
    return true;
}
QString fallback(const QString &field)
{
    if (field.startsWith("layer:"))
        return "base";
    if (field.startsWith("assign:"))
        return "key:" + field.sliced(7);
    if (const auto *control = mousebuttons::find(field))
        return QString::fromLatin1(control->fallback);
    return {};
}
static bool reachable(const Map &map, auto matches)
{
    // A layer key cannot invoke its own secondary binding. A saved
    // secondary layer needs a local selector or an explicit shared source.
    bool layer = map.sharedShift;
    for (const auto &binding : map.normal) {
        if (matches(binding))
            return true;
        layer |= binding.layer;
    }
    if (layer) {
        for (auto it = map.shifted.cbegin(); it != map.shifted.cend(); ++it) {
            const auto primary = map.normal.constFind(it.key());
            if (primary != map.normal.cend() && !primary->layer && matches(*it))
                return true;
        }
    }
    return false;
}
bool Map::hasText() const
{
    return reachable(*this, [](const Binding &binding) { return binding.macro && usesText(*binding.macro); });
}
bool Map::hasLaunch() const
{
    return reachable(*this, [](const Binding &binding) {
        return !binding.shortcut.isEmpty() || (binding.macro && usesLaunch(*binding.macro));
    });
}
QStringList Map::scriptControls(bool mouse) const
{
    QStringList result;
    for (const auto &field : fields(mouse)) {
        if (mouse && mousebuttons::rotation(field)) continue;
        const bool secondary = field.startsWith("layer:");
        const int bit = mouse ? mousebuttons::binding(field)->bit() :
            1 << (field.sliced(field.indexOf('F') + 1).toInt() - 1);
        if (secondary && ((!selectors && !sharedShift) || (bit & selectors))) continue;
        if ((secondary ? shifted : normal).value(bit).script) result.append(field);
    }
    return result;
}

std::optional<Map> compile(const QVariantMap &values, bool mouse)
{
    Map result;
    const auto option = values.value(shiftField(mouse), false);
    if (option.typeId() != QMetaType::Bool) return {};
    result.sharedShift = option.toBool();
    for (const auto &field : fields(mouse)) {
        const auto *control = mouse ? mousebuttons::binding(field) : nullptr;
        const bool shifted = field.startsWith("layer:");
        if (control && shifted && ((!result.selectors && !result.sharedShift) ||
                !mousebuttons::allowsLayer(values.value(control->field, control->fallback), field)))
            continue;
        const auto raw = values.value(field, fallback(field));
        const auto value = raw.toString();
        if (control && control->rotation()) {
            if (!reviewable(field, raw)) return {};
            if (value == "base" || value == "native") continue;
            const int direction = control->slot == mousebuttons::scrollUp.slot ? 1 : -1;
            (shifted ? result.shiftedRotation : result.rotation).insert(direction, parse(value).value_or(Binding{}));
            result.custom = true;
            continue;
        }
        Binding binding;
        if (raw.typeId() == QMetaType::QVariantMap) {
            binding.macro = macro(QJsonObject::fromVariantMap(raw.toMap()));
            if (!binding.macro)
                return {};
        } else if (raw.typeId() == QMetaType::QString && value.startsWith(launchPrefix)) {
            binding.shortcut = shortcutId(value);
            if (binding.shortcut.isEmpty())
                return {};
        } else {
            if (!valid(field, raw))
                return {};
            if (value == "base" || value == "native" || (!shifted && sensitivityName(value)))
                continue;
            if (value == "script")
                binding.script = true;
            else if (value == "profileCycle")
                binding.device = DeviceCommand::ProfileCycle;
            else if (value == "battery")
                binding.device = DeviceCommand::Battery;
            else
                binding = value == "layer" ? Binding{{}, true} : parse(value).value_or(Binding{});
        }
        const int bit = control ? control->bit() : 1 << (field.sliced(field.indexOf('F') + 1).toInt() - 1);
        if (binding.layer)
            result.selectors |= bit;
        // A sharing preference alone never diverts the row or opens a
        // virtual device. A shared secondary override can be the only action.
        if (mouse ? value != "off" && !binding.layer && !sensitivityName(value)
                  : values.contains(field) && (!shifted || result.sharedShift))
            result.custom = true;
        if (shifted) {
            // DPI and script presses run outside the virtual input sink.
            // They still replace playback started on the other layer of
            // this slot. A DPI-only map needs no virtual input device.
            const bool primaryDpi = mouse && !result.normal.contains(bit);
            auto &primary = result.normal[bit];
            if ((primaryDpi || primary.script) && binding.macro)
                primary.device = DeviceCommand::CancelPlayback;
            if ((sensitivityName(value) || binding.script) && primary.macro)
                binding.device = DeviceCommand::CancelPlayback;
            result.shifted.insert(bit, binding);
        } else
            result.normal.insert(bit, binding);
    }
    return result;
}
int RowControl::inspect() const
{
    if (!sameUnit || !sameUnit())
        throw QStringLiteral("Cannot confirm the original keyboard. Reconnect it and retry.");
    const auto feature = request(0, 0, QByteArray::fromHex("8010"));
    if (feature.size() != 16 || !feature[0] || quint8(feature[0]) == 0xff ||
        (quint8(feature[1]) & 0xe0) || feature[2])
        throw QStringLiteral("This firmware does not support the programmable F row.");
    const int index = quint8(feature[0]);
    const auto count = request(index, 0, {});
    if (count.size() != 16 || count[0] != 12)
        throw QStringLiteral("Unexpected programmable key count.");
    return index;
}
static void divert(const Exchange &request, int feature, bool enable)
{
    // G-key v0 has no diversion readback. A timeout can still have taken effect.
    if (request(feature, 2, QByteArray(1, char(enable))).size() != 16)
        throw QStringLiteral("Keyboard did not acknowledge F-row control.");
}
void Diversion::start(const RowControl &control, const std::function<bool()> &ready)
{
    if (feature)
        throw QStringLiteral("Release the current F row before taking control.");
    const int index = control.inspect();
    if (!ready())
        return;
    feature = index;
    try {
        divert(control.request, feature, true);
        confirmed = true;
    } catch (const QString &) {
        // One cleanup attempt if the press stream may already be active.
        stop(control);
        throw;
    }
}
void Diversion::stop(const RowControl &control)
{
    if (feature) {
        confirmed = false;
        // The receiver slot can outlive its occupant, even on a lost reply.
        if (control.inspect() != feature)
            throw QStringLiteral("The programmable row changed. Reconnect before retrying.");
        divert(control.request, feature, false);
        feature = 0;
    }
}
int report(const QByteArray &packet, int feature, int address)
{
    if (packet.size() < 4 || (packet[0] != 0x10 && packet[0] != 0x11) ||
        quint8(packet[1]) != address || (address != 0xff && (address < 1 || address > 6)))
        return IgnoreRow;
    // A receiver may keep the same HID child across a sleep or cable swap.
    if (address != 0xff && packet.size() == 7 && packet[0] == 0x10 &&
        (packet[2] == 0x40 || packet[2] == 0x41))
        return DisconnectedRow;
    if (feature < 1 || feature >= 255 || quint8(packet[2]) != feature || packet[3] != 0)
        return IgnoreRow;
    if (packet.size() != 20 || packet[0] != 0x11 || packet[6] || packet[7] || (packet[5] & 0xf0))
        return MalformedRow;
    return quint8(packet[4]) | (quint8(packet[5]) << 8);
}
int scriptNumber(int bit)
{
    return std::has_single_bit(unsigned(bit)) ? std::bit_width(unsigned(bit)) : 0;
}
QList<Edge> Held::update(int buttons, const Map &bindings, bool enabled, bool other)
{
    keys.update(buttons, bindings.selectors, enabled, other && bindings.sharedShift);
    return dispatch(keys, bindings, enabled ? Dispatch::All : Dispatch::Blocked);
}
QList<Edge> Held::dispatch(const Buttons &report, const Map &bindings, Dispatch mode)
{
    QList<Edge> changes;
    const int previousScripts = scripted;
    for (int bit = 1; bit <= 0x800; bit <<= 1) {
        if ((sent & bit) && (!(report.down & bit) || mode != Dispatch::All)) {
            if (!(scripted & bit))
                changes.append(Edge{bit, {}});
            scripted &= ~bit;
            sent &= ~bit;
        }
    }
    const int presses = mode == Dispatch::Blocked ? 0 : report.pressed;
    for (auto it = bindings.normal.cbegin(); presses && it != bindings.normal.cend(); ++it) {
        const int bit = it.key();
        if (!(presses & bit) || (report.shifts & bit))
            continue;
        const bool shifted = report.shifts || (report.external && bindings.sharedShift);
        const auto &binding = shifted ? bindings.shifted.value(bit, it.value()) : it.value();
        if (mode == Dispatch::DeviceOnly) {
            if (binding.device == DeviceCommand::ProfileCycle || binding.device == DeviceCommand::Battery)
                changes.append(Edge{bit, {}, {}, binding.device});
        } else if (binding.script) {
            // The script route consumes its own paired edges. Retire the
            // previous slot through the regular dispatcher first.
            if (binding.device == DeviceCommand::CancelPlayback)
                changes.append(Edge{bit, {}, {}, binding.device});
            sent |= bit;
            scripted |= bit;
        } else if (binding.device != DeviceCommand::None || !binding.shortcut.isEmpty() || binding.audio != Audio::None) {
            changes.append(Edge{bit, {}, {}, binding.device, binding.shortcut, Wheel::None, binding.audio});
        } else if (!binding.codes.isEmpty() || binding.macro || binding.wheel != Wheel::None) {
            changes.append(Edge{bit, binding.codes, binding.macro, {}, {}, binding.wheel, Audio::None});
            if (binding.tap)
                changes.append(Edge{bit, {}});
            else
                sent |= bit;
        }
    }
    // The 8110 producer visits changed bits in order, interleaving presses
    // and releases. Finish regular dispatch and cancellation first.
    for (int changed = previousScripts ^ scripted; changed; changed &= changed - 1) {
        const int bit = changed & -changed;
        changes.append(Edge{bit, {}});
        changes.last().script = (scripted & bit) ? 1 : -1;
    }
    return changes;
}
void Held::cancel()
{
    keys.cancel();
    sent = scripted = 0;
}
}
