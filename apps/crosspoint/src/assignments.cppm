module;
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QVariantMap>
#include <QStringList>
#include <optional>
#include <functional>

export module crosspoint.assignments;

export namespace crosspoint::actions
{
const QList<int> &outputCodes();
QVariantList catalog();
QStringList sensitivityChoices();
QStringList quickChoices(const QString &field);
struct MacroInput {
    int cost, hold;
};
std::optional<MacroInput> macroInput(const QString &action);
QStringList specials(bool mouse, bool shifted);
// A valid output can have no physical key on the edited keyboard.
bool commandKey(const QString &name);
bool validChord(const QList<int> &codes);
QString commandAction(const QString &keys);
QString label(const QVariant &action);
QString shortcutId(const QString &code);
QStringList fields(bool mouse);
bool valid(const QString &field, const QVariant &action);
// Headless review covers local actions only. Check stored changes first,
// then the resolved assignments (unprefixed, including dormant layers).
// Profile Cycle enters the latter check through its own game-wide plan.
bool reviewable(const QString &field, const QVariant &action);
bool reviewableTransition(const QVariantMap &before, const QVariantMap &after, bool mouse);
QString fallback(const QString &field);
// Receiving another unit's selector is a profile setting on the destination.
// The two names give each device family the appropriate panel lock.
QString shiftField(bool mouse);

enum class Mode { Once, Repeat, Toggle, Sequence };
enum class Wheel { None, Up, Down, Left, Right };
enum class Audio { None, Output, Input };
enum class DeviceCommand { None, ProfileCycle, Battery, CancelPlayback };
enum class Actuation { Tap, Down, Up };
inline constexpr int textUnitMs = 10;
// Nine millisecond digits. Even two consecutive intervals fit in one Qt timer.
inline constexpr int maxMacroSteps = 128;
inline constexpr int maxMacroTime = 999'999'999;
constexpr int macroGap(int delay, int pause, bool last, bool loops, bool entersHold)
{
    if (!last || loops)
        return delay ? delay : pause ? pause : 25;
    if (!delay && pause)
        return pause;
    return entersHold ? 25 : 0;
}
struct Step {
    QList<int> codes;
    int hold = 50, pause = 50;
    Wheel wheel = Wheel::None;
    Actuation actuation = Actuation::Tap;
    QString text;
    QString shortcut;
    bool repeatExternal = false;
    bool operator==(const Step &) const = default;
};
struct Macro {
    Mode mode = Mode::Once;
    QList<Step> press, hold, release;
    bool operator==(const Macro &) const = default;
};
bool validEdges(const Macro &macro, QString *problem = nullptr);
bool usesText(const Macro &macro);
bool usesLaunch(const Macro &macro);
std::optional<Macro> macro(const QJsonObject &data, QString *problem = nullptr);

struct Binding {
    QList<int> codes;
    bool layer = false, tap = false;
    std::optional<Macro> macro;
    DeviceCommand device = DeviceCommand::None;
    QString shortcut;
    Wheel wheel = Wheel::None;
    Audio audio = Audio::None;
    bool script = false;
    bool operator==(const Binding &) const = default;
};
struct Map {
    QMap<int, Binding> normal, shifted;
    bool custom = false;
    int selectors = 0;
    bool sharedShift = false;
    // Indexed by signed direction (+1 up, -1 down). An absent entry
    // inherits Primary, then native scrolling. An empty binding disables.
    QMap<int, Binding> rotation, shiftedRotation;
    bool usesWheelInputs() const { return !rotation.isEmpty() || !shiftedRotation.isEmpty(); }
    bool hasText() const;
    bool hasLaunch() const;
    QStringList scriptControls(bool mouse) const;
    bool operator==(const Map &) const = default;
};
std::optional<Map> compile(const QVariantMap &values, bool mouse);
using Exchange = std::function<QByteArray(int index, int function, const QByteArray &payload)>;
struct RowControl {
    Exchange request;
    std::function<bool()> sameUnit;
    int inspect() const;
};
// A failed acknowledgement leaves the row in an unknown state. Reconcile
// it before acquiring a new lease. Only a confirmed lease accepts events.
class Diversion {
public:
    void start(const RowControl &control, const std::function<bool()> &ready);
    void stop(const RowControl &control);
    int active() const { return confirmed ? feature : 0; }
    bool pending() const { return feature && !confirmed; }
private:
    int feature = 0;
    bool confirmed = false;
};
// A nonnegative value is a complete down mask, including all keys up.
enum RowNotice { IgnoreRow = -1, DisconnectedRow = -2, MalformedRow = -3 };
int report(const QByteArray &packet, int feature, int address);
// One-based physical report position used by the script callback.
int scriptNumber(int bit);

// Consume the complete down bitmap. Preserve the exact action chosen on
// press until release, including when the layer key comes up first.
struct Edge {
    int bit;
    QList<int> codes;
    std::optional<Macro> macro;
    DeviceCommand device = DeviceCommand::None;
    QString shortcut;
    Wheel wheel = Wheel::None;
    Audio audio = Audio::None;
    int script = 0; // Paired +1 / -1 transitions, independent of the current layer.
    bool operator==(const Edge &) const = default;
};
// One report chooses the layer for both DPI and dispatched actions. Only
// fresh presses may start an action, including after cancellation or lock.
struct Buttons {
    int down = 0, pressed = 0, shifts = 0;
    bool external = false;
    bool shifted() const { return shifts || external; }
    void update(int mask, int selectors, bool enabled, bool other = false)
    {
        pressed = enabled ? mask & ~down : 0;
        down = mask;
        external = enabled && other;
        shifts = enabled ? (shifts & down) | (pressed & selectors) : 0;
    }
    void cancel() { pressed = shifts = 0; external = false; }
};

// Only local selector bits can become sources. External state is sampled
// at the next press, never echoed back to the original device.
class ShiftHolders {
public:
    bool set(const QString &unit, bool down)
    {
        if (!down) return active.remove(unit);
        if (active.contains(unit)) return false;
        active.insert(unit);
        return true;
    }
    bool other(const QString &unit) const { return active.size() > int(active.contains(unit)); }
    const QSet<QString> &units() const { return active; }
    void clear() { active.clear(); }
private:
    QSet<QString> active;
};

// A physical report can drive the resident while the compositor is still
// discovering virtual input devices. Never buffer presses for later replay.
enum class Dispatch { Blocked, DeviceOnly, All };

class Held {
public:
    QList<Edge> update(int buttons, const Map &bindings, bool enabled, bool other = false);
    bool selecting() const { return keys.shifts != 0; }
    QList<Edge> dispatch(const Buttons &report, const Map &bindings, Dispatch mode);
    void cancel(); // Release the sink separately. Keep the physical mask.
private:
    Buttons keys;
    int sent = 0, scripted = 0;
};
}
