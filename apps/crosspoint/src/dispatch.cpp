module;
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <functional>
#include <iterator>
#include <linux/uinput.h>
#include <memory>
#include <sys/ioctl.h>
#include <unistd.h>
#include <utility>

module crosspoint.dispatch;
import crosspoint.assignments;

namespace crosspoint::actions
{
namespace
{
bool mouseButton(int code)
{
    return code >= BTN_MOUSE && code < BTN_JOYSTICK;
}

bool playable(const Macro &macro)
{
    if (macro.mode < Mode::Once || macro.mode > Mode::Sequence)
        return false;
    qsizetype remaining = 128;
    for (const auto *section : {&macro.press, &macro.hold, &macro.release}) {
        if (section->size() > remaining)
            return false;
        remaining -= section->size();
        for (const auto &step : *section) {
            if (step.hold < 0 || step.hold > maxMacroTime || step.pause < 0 || step.pause > maxMacroTime ||
                !validChord(step.codes))
                return false;
            if (step.wheel != Wheel::None && (step.wheel < Wheel::Up || step.wheel > Wheel::Right ||
                                              step.hold || !step.codes.isEmpty()))
                return false;
            if (step.wheel == Wheel::None && step.codes.isEmpty() && step.text.isEmpty() &&
                step.shortcut.isEmpty() && !step.hold)
                return false;
        }
    }
    return true;
}

struct Run {
    Macro macro;
    Wheel direct = Wheel::None;
    enum Phase { Press, Hold, Release, Restart } phase = Press;
    enum class Pending { None, Held, Lifted } pending = Pending::None;
    qsizetype index = 0, textOffset = 0;
    bool ending = false;
    bool tapping = false;
    bool coolingDown = false;
    quint64 check = 0, launchTicket = 0;
    qint64 due = -1;
    // A macro has only one repeating section. Index by step so that two
    // intentional uses of the same external action remain independent.
    QMap<qsizetype, qint64> nextExternal;
    Dispatcher::Launch launch;

    // G HUB has one pending press per playing sequence. Its lift belongs
    // to the next pass even if it arrives before the current one finishes.
    void trigger(bool lift)
    {
        if (macro.mode == Mode::Toggle) {
            if (!lift) ending = !ending;
        } else if (lift) {
            if (pending == Pending::Held)
                pending = Pending::Lifted;
            // A script can deliver two presses before a single release.
            // The current hold must finish as well as the pending one.
            ending = macro.mode != Mode::Once;
        } else if (pending == Pending::None && !usesText(macro)) {
            // Text must never be replayed into a later focus.
            pending = Pending::Held;
        }
    }

    const QList<Step> &steps() const
    {
        return phase == Press ? macro.press : phase == Hold ? macro.hold : macro.release;
    }

    bool repeating() const
    {
        return phase == Hold || (phase == Press && (macro.mode == Mode::Repeat || macro.mode == Mode::Toggle));
    }

    bool idleLoop() const
    {
        if (ending || !repeating() || nextExternal.isEmpty() || index != steps().size())
            return false;
        // A lane with only single-use external actions and delays can
        // sleep after the first iteration until lift or toggle.
        for (const auto &step : steps())
            if (step.repeatExternal || !step.text.isEmpty() || !step.codes.isEmpty() || step.wheel != Wheel::None)
                return false;
        return true;
    }

    const Step *upcoming()
    {
        if (idleLoop())
            return nullptr;
        if (phase == Press && index == macro.press.size()) {
            if (macro.mode == Mode::Once || (ending && macro.mode != Mode::Sequence))
                return nullptr;
            if (macro.mode == Mode::Sequence)
                phase = Hold;
            index = 0;
        }
        // Check the lift only at the end of a hold iteration. Even a
        // quick tap runs a nonempty hold lane once before Release.
        if (phase == Hold && index == macro.hold.size()) {
            if (ending)
                phase = Release;
            index = 0;
        }
        return index < steps().size() ? &steps().at(index) : nullptr;
    }

    // Finish instant steps and acknowledged external requests identically.
    // Keep the current phase until the timer fires so a lift in the gap
    // can still stop a repeat or enter the release lane.
    bool continueAfter(qint64 now, int gap)
    {
        if (gap) {
            due = now + gap;
            return true;
        }
        auto next = *this;
        if (next.upcoming()) {
            due = now + 1;
            return true;
        }
        *this = std::move(next);
        due = -1;
        // An empty Hold waits for lift even when Release is empty too.
        // A press-only Sequence still owns the control until then.
        if (idleLoop() || phase == Hold)
            return true;
        if (pending == Pending::None)
            return false;
        // Keep the pending press cancellable through the final lift. Start
        // a new activation on the next tick, including fresh shortcut checks.
        phase = Restart;
        due = now + 1;
        return true;
    }
};

class VirtualInput final : public Dispatcher::Sink
{
    int keyboard = -1, pointer = -1;

    static bool create(int &device, const QList<int> &codes, bool mouse)
    {
        if (codes.isEmpty())
            return true;
        device = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        if (device < 0 || ::ioctl(device, UI_SET_EVBIT, EV_KEY) < 0)
            return false;
        for (int code : codes)
            if (::ioctl(device, UI_SET_KEYBIT, code) < 0)
                return false;
        // Buttons, wheel and authorized relative motion use one virtual mouse.
        if (mouse && (::ioctl(device, UI_SET_EVBIT, EV_REL) < 0 ||
                      ::ioctl(device, UI_SET_RELBIT, REL_X) < 0 ||
                      ::ioctl(device, UI_SET_RELBIT, REL_Y) < 0 ||
                      ::ioctl(device, UI_SET_RELBIT, REL_WHEEL) < 0 ||
                      ::ioctl(device, UI_SET_RELBIT, REL_HWHEEL) < 0 ||
                      ::ioctl(device, UI_SET_RELBIT, REL_WHEEL_HI_RES) < 0 ||
                      ::ioctl(device, UI_SET_RELBIT, REL_HWHEEL_HI_RES) < 0))
            return false;
        uinput_setup setup{};
        setup.id.bustype = BUS_VIRTUAL;
        setup.id.product = mouse ? 2 : 1;
        setup.id.version = 1;
        std::snprintf(setup.name, sizeof setup.name, "Crosspoint %s", mouse ? "Pointer" : "Keyboard");
        return ::ioctl(device, UI_DEV_SETUP, &setup) == 0 && ::ioctl(device, UI_DEV_CREATE) == 0;
    }

    static void destroy(int &device)
    {
        if (device < 0)
            return;
        ::ioctl(device, UI_DEV_DESTROY);
        ::close(std::exchange(device, -1));
    }

    template<int N>
    static bool submit(int fd, input_event (&packet)[N])
    {
        packet[N - 1].type = EV_SYN;
        packet[N - 1].code = SYN_REPORT;
        ssize_t sent;
        do {
            sent = ::write(fd, packet, sizeof packet);
        } while (sent < 0 && errno == EINTR);
        return sent == sizeof packet;
    }

public:
    QString open(const QList<int> &keys, const QList<int> &buttons) override
    {
        if (!create(keyboard, keys, false) || !create(pointer, buttons, true))
            return QStringLiteral("Could not create virtual input devices. Check access to /dev/uinput.");
        return {};
    }
    bool send(int code, bool down) override
    {
        input_event packet[2]{};
        packet[0].type = EV_KEY;
        packet[0].code = code;
        packet[0].value = down;
        return submit(mouseButton(code) ? pointer : keyboard, packet);
    }
    bool moveRelative(int dx, int dy) override
    {
        input_event packet[3]{};
        packet[0].type = packet[1].type = EV_REL;
        packet[0].code = REL_X;
        packet[0].value = dx;
        packet[1].code = REL_Y;
        packet[1].value = dy;
        return submit(pointer, packet);
    }
    bool scroll(Wheel direction) override
    {
        const bool horizontal = direction == Wheel::Left || direction == Wheel::Right;
        const int tick = direction == Wheel::Up || direction == Wheel::Right ? 1 : -1;
        input_event packet[3]{};
        packet[0].type = packet[1].type = EV_REL;
        packet[0].code = horizontal ? REL_HWHEEL : REL_WHEEL;
        packet[0].value = tick;
        packet[1].code = horizontal ? REL_HWHEEL_HI_RES : REL_WHEEL_HI_RES;
        packet[1].value = 120 * tick;
        return submit(pointer, packet);
    }
    void close() override
    {
        destroy(pointer);
        destroy(keyboard);
    }
};
}

class Dispatcher::Impl
{
public:
    explicit Impl(std::unique_ptr<Sink> output) : sink(std::move(output)) {}
    std::unique_ptr<Sink> sink;
    std::function<bool(const QString &)> textOutput;
    Prepare prepare;
    std::function<void(quint64)> cancel;
    quint64 serial = 0;
    QString failure;
    bool running = false;
    using Source = std::pair<QString, int>;
    QMap<Source, QList<int>> held;
    QMap<Source, Run> runs;
    QMap<int, int> owners;
    QList<int> order;

    using Selection = std::function<bool(const Source &, const Run *)>;

    void retire(QMap<Source, Run>::iterator first, QMap<Source, Run>::iterator last,
                const Selection &selected = {})
    {
        QList<quint64> pending;
        while (first != last) {
            if (selected && !selected(first.key(), &first.value())) {
                ++first;
                continue;
            }
            if (first->check)
                pending.append(first->check);
            if (first->launchTicket)
                pending.append(first->launchTicket);
            first = runs.erase(first);
        }
        // A provider can acknowledge synchronously from cancellation. No
        // retiring ticket may still resolve, even when stopping every slot.
        if (!pending.isEmpty() && cancel) {
            const auto notify = cancel;
            for (const auto ticket : std::as_const(pending))
                notify(ticket);
        }
    }

    void shutdown(bool failed = false)
    {
        if (!running)
            return;
        // Even a failed write may have delivered EV_KEY before SYN_REPORT.
        // Give each remaining code a release, then retire both endpoints.
        for (auto it = order.crbegin(); it != order.crend(); ++it)
            if (!sink->send(*it, false))
                failed = true;
        sink->close();
        held.clear();
        owners.clear();
        order.clear();
        running = false;
        if (failed)
            failure = QStringLiteral("Virtual input failed.");
        retire(runs.begin(), runs.end());
    }

    bool transition(int code, bool down)
    {
        if (down)
            order.append(code);
        if (!sink->send(code, down)) {
            shutdown(true);
            return false;
        }
        if (!down) {
            order.removeOne(code);
            owners.remove(code);
        }
        return true;
    }

    // Remove the whole selection before lifting anything. Device IDs and
    // control numbers have no relationship to the order of physical presses.
    bool release(const Selection &selected)
    {
        for (auto it = held.begin(); it != held.end();) {
            const auto run = runs.constFind(it.key());
            if (!selected(it.key(), run == runs.cend() ? nullptr : &run.value())) {
                ++it;
                continue;
            }
            for (int code : it.value())
                --owners[code];
            it = held.erase(it);
        }
        for (auto i = order.size(); i > 0; --i) {
            const int code = order[i - 1];
            if (!owners.value(code) && !transition(code, false))
                return false;
        }
        retire(runs.begin(), runs.end(), selected);
        return true;
    }

    // Retain press order for cancellation. An explicit Up can remove
    // any owned key, while a tap releases just its own chord in reverse.
    bool keys(const Source &source, const QList<int> &codes, bool down, qsizetype keep = 0)
    {
        if (keep == codes.size())
            return true;
        auto &owned = held[source];
        if (down) {
            for (auto i = keep; i < codes.size(); ++i) {
                const int code = codes[i];
                owned.append(code);
                if (++owners[code] == 1 && !transition(code, true))
                    return false;
            }
        } else {
            for (auto i = codes.size(); i > keep; --i) {
                const int code = codes[i - 1];
                owned.removeOne(code);
                if (--owners[code] == 0 && !transition(code, false))
                    return false;
            }
            if (owned.isEmpty())
                held.remove(source);
        }
        return true;
    }

    bool scroll(Wheel wheel)
    {
        if (sink->scroll(wheel))
            return true;
        shutdown(true);
        return false;
    }
};

Dispatcher::Dispatcher() : Dispatcher(std::make_unique<VirtualInput>()) {}
Dispatcher::Dispatcher(std::unique_ptr<Sink> sink) : impl(std::make_unique<Impl>(std::move(sink))) {}
Dispatcher::~Dispatcher() { stop(); }

bool Dispatcher::start()
{
    if (impl->running)
        return true;
    QList<int> keys, buttons;
    for (int code : outputCodes())
        (mouseButton(code) ? buttons : keys).append(code);
    impl->failure = impl->sink->open(keys, buttons);
    if (!impl->failure.isEmpty()) {
        impl->sink->close();
        return false;
    }
    impl->running = true;
    return true;
}

bool Dispatcher::setTextOutput(std::function<bool(const QString &)> output)
{
    impl->textOutput = std::move(output);
    return impl->textOutput || impl->release([](const auto &, const Run *run) {
        return run && usesText(run->macro);
    });
}

void Dispatcher::setExternalOutput(Prepare prepare, std::function<void(quint64)> cancel)
{
    if (impl->prepare) {
        cancelLaunches();
    }
    impl->prepare = std::move(prepare);
    impl->cancel = std::move(cancel);
}

bool Dispatcher::awaitingCheck(quint64 check) const
{
    if (check)
        for (const auto &run : std::as_const(impl->runs))
            if (run.check == check)
                return true;
    return false;
}

bool Dispatcher::finishCheck(quint64 check, Launch launch, qint64 now)
{
    if (!check)
        return true;
    for (auto it = impl->runs.begin(); it != impl->runs.end(); ++it) {
        if (it->check != check)
            continue;
        const auto source = it.key();
        if (!launch) {
            impl->runs.erase(it);
            return true;
        }
        it->check = 0;
        it->launch = std::move(launch);
        return play(source.first, source.second, now);
    }
    return true;
}

bool Dispatcher::awaitingLaunch(quint64 ticket) const
{
    if (ticket)
        for (const auto &run : std::as_const(impl->runs))
            if (run.launchTicket == ticket)
                return true;
    return false;
}

void Dispatcher::finishLaunch(quint64 ticket, bool success, qint64 now)
{
    if (!ticket)
        return;
    for (auto it = impl->runs.begin(); it != impl->runs.end(); ++it) {
        if (it->launchTicket != ticket)
            continue;
        // Launch steps cannot own keys. A failure retires only this slot,
        // without sending its suffix or advancing to the release lane.
        it->launchTicket = 0;
        const auto position = it->index - 1;
        if (success && it->repeating())
            it->nextExternal.insert(position, now + 1000);
        if (!success || !it->continueAfter(now, it->steps().at(position).pause))
            impl->runs.erase(it);
        return;
    }
}

bool Dispatcher::cancelLaunches()
{
    return impl->release([](const auto &, const Run *run) { return run && usesLaunch(run->macro); });
}

bool Dispatcher::set(const QString &unit, int slot, const QList<int> &codes)
{
    if (!impl->running) {
        if (impl->failure.isEmpty())
            impl->failure = QStringLiteral("Start assignments first.");
        return false;
    }
    if (!validChord(codes)) {
        impl->failure = QStringLiteral("Invalid key combination.");
        return false;
    }
    if (unit.isEmpty() || slot < 0) {
        impl->failure = QStringLiteral("Invalid assignment source.");
        return false;
    }
    impl->failure.clear();
    const auto source = std::pair{unit, slot};
    const auto previous = impl->held.value(source);
    // Replacing Ctrl+A with Ctrl+B keeps Ctrl down. If the modifiers
    // change or a macro is replaced, release the old keys first.
    qsizetype common = 0;
    const auto run = impl->runs.find(source);
    if (run == impl->runs.end()) {
        while (common < previous.size() && common < codes.size() && previous[common] == codes[common])
            ++common;
    }
    if (!impl->keys(source, previous, false, common) || !impl->keys(source, codes, true, common))
        return false;
    if (run != impl->runs.end())
        impl->retire(run, std::next(run));
    return true;
}

bool Dispatcher::moveRelative(int dx, int dy)
{
    if (!impl->running) return false;
    if (impl->sink->moveRelative(dx, dy)) return true;
    impl->shutdown(true);
    return false;
}
bool Dispatcher::tick(Wheel direction)
{
    return impl->running && direction != Wheel::None && impl->scroll(direction);
}

bool Dispatcher::turn(const QString &unit, const Map &map, int detents, bool shifted)
{
    if (!impl->running || unit.isEmpty() || !map.usesWheelInputs() || detents < -32 || detents > 32)
        return false;
    const int sign = detents > 0 ? 1 : -1;
    const auto &layer = shifted && map.shiftedRotation.contains(sign) ? map.shiftedRotation : map.rotation;
    const auto binding = layer.constFind(sign);
    // One pulse per full detent. Holding a mapped button has its own
    // repeat timer and key ownership, independent of this transient source.
    constexpr int pulse = 1 << 12;
    for (; detents; detents -= sign) {
        if (binding == layer.cend()) {
            if (!tick(sign > 0 ? Wheel::Up : Wheel::Down)) return false;
        } else if (binding->wheel != Wheel::None) {
            if (!tick(binding->wheel)) return false;
        } else if (binding->macro) {
            // The only compound wheel action is the built-in double-click.
            for (int click = 0; click < 2; ++click)
                if (!set(unit, pulse, {BTN_LEFT}) || !set(unit, pulse, {})) return false;
        } else if (!binding->codes.isEmpty() && (!set(unit, pulse, binding->codes) || !set(unit, pulse, {})))
            return false;
    }
    return true;
}

bool Dispatcher::apply(const QString &unit, const Edge &edge, qint64 now)
{
    // A command on the other layer takes over this slot. An ordinary
    // release would leave its previous toggle running in the background.
    if (edge.device != DeviceCommand::None || !edge.shortcut.isEmpty() || edge.audio != Audio::None)
        return set(unit, edge.bit, {});
    const auto source = std::pair{unit, edge.bit};
    if (edge.wheel != Wheel::None) {
        if (!set(unit, edge.bit, {}))
            return false;
        impl->runs.insert(source, Run{{}, edge.wheel});
        return play(unit, edge.bit, now);
    }
    auto it = impl->runs.find(source);
    if (it != impl->runs.end() && it->direct == Wheel::None) {
        const auto mode = it->macro.mode;
        const bool lift = !edge.macro && edge.codes.isEmpty();
        if (lift || (edge.macro && it->macro == *edge.macro)) {
            it->trigger(lift);
            if (it->check) {
                // A quick tap still runs its first pass after validation.
                // Toggling off before the first step cancels it outright.
                if (it->ending && mode == Mode::Toggle)
                    return set(unit, edge.bit, {});
                return true;
            }
            if (it->ending && it->coolingDown)
                return endPass(unit, edge.bit, now);
            if (it->ending && it->due < 0 && !it->launchTicket)
                return play(unit, edge.bit, now);
            return true;
        }
    }
    if (!edge.macro)
        return set(unit, edge.bit, edge.codes);
    if (!set(unit, edge.bit, {}))
        return false;
    // Reject malformed in-memory steps before sending even the first Down.
    if (!playable(*edge.macro) || !validEdges(*edge.macro, &impl->failure)) {
        if (impl->failure.isEmpty())
            impl->failure = QStringLiteral("Invalid macro output.");
        return false;
    }
    if (usesText(*edge.macro)) {
        if (!impl->textOutput) {
            impl->failure = QStringLiteral("Text output is unavailable.");
            return false;
        }
        // A second message must not interleave with the first, or start
        // later in a different focused app. Ignore the entire new press,
        // including its prefix keys. Same-slot toggles were handled above.
        for (const auto &run : std::as_const(impl->runs))
            if (usesText(run.macro))
                return true;
    }
    return begin(unit, edge.bit, *edge.macro, false, now);
}

bool Dispatcher::begin(const QString &unit, int slot, const Macro &macro, bool lifted, qint64 now)
{
    const auto source = std::pair{unit, slot};
    QStringList ids;
    for (const auto *section : {&macro.press, &macro.hold, &macro.release})
        for (const auto &step : *section) {
            if (!step.shortcut.isEmpty() && !ids.contains(step.shortcut))
                ids.append(step.shortcut);
        }
    Run run{macro};
    run.ending = lifted && macro.mode != Mode::Once;
    if (!ids.isEmpty()) {
        if (!impl->prepare) {
            impl->failure = QStringLiteral("Shortcut launching is unavailable.");
            return false;
        }
        const auto check = run.check = ++impl->serial;
        impl->runs.insert(source, std::move(run));
        // Register first. A provider can finish or reject synchronously.
        const auto prepare = impl->prepare;
        prepare(unit, ids, check, now);
        return impl->running;
    }
    impl->runs.insert(source, std::move(run));
    return play(unit, slot, now);
}

bool Dispatcher::endPass(const QString &unit, int slot, qint64 now)
{
    // The lift cancelled this pass before its external action was sent.
    // Skip its suffix and release only keys pressed in this iteration.
    // The release lane still owns any keys inherited from the press lane.
    const auto source = std::pair{unit, slot};
    auto &run = impl->runs[source];
    qsizetype keep = 0;
    if (run.phase == Run::Hold)
        for (const auto &step : run.macro.press)
            keep += (step.actuation == Actuation::Down) - (step.actuation == Actuation::Up);
    if (!impl->keys(source, impl->held.value(source), false, keep))
        return false;
    run.index = run.steps().size();
    run.coolingDown = false;
    return play(unit, slot, now);
}

bool Dispatcher::play(const QString &unit, int slot, qint64 now)
{
    const auto source = std::pair{unit, slot};
    auto &run = impl->runs[source];
    if (run.direct != Wheel::None) {
        run.due = now + 100;
        return impl->scroll(run.direct);
    }
    if (run.phase == Run::Restart) {
        const auto previous = impl->runs.take(source);
        return begin(unit, slot, previous.macro, previous.pending == Run::Pending::Lifted, now);
    }
    // Start each interval at the actual transition. A late callback can
    // release a chord and start at most one new step for this slot.
    if (run.tapping) {
        const auto &tap = run.steps().at(run.index - 1);
        if (!impl->keys(source, tap.codes, false))
            return false;
        run.tapping = false;
        if (tap.pause > 0) {
            run.due = now + tap.pause;
            return true;
        }
    }
    const auto *step = run.upcoming();
    if (step) {
        if (!step->text.isEmpty()) {
            // A surrogate pair is one output with two units of delay. The
            // last character also gets its delay before the ordinary gap.
            const int units = step->text.at(run.textOffset).isHighSurrogate() ? 2 : 1;
            const auto scalar = step->text.sliced(run.textOffset, units);
            run.due = now + textUnitMs * units;
            run.textOffset += units;
            if (run.textOffset == step->text.size()) {
                run.textOffset = 0;
                ++run.index;
                run.due += step->pause;
            }
            if (impl->textOutput && impl->textOutput(scalar))
                return true;
            impl->runs.remove(source);
            impl->failure = QStringLiteral("Could not send macro text.");
            return false;
        }
        const auto position = run.index++;
        if (!step->shortcut.isEmpty()) {
            const qint64 earliest = run.repeating() ? run.nextExternal.value(position, -1) : -1;
            run.coolingDown = false;
            // A lift during the prefix must have the same effect as a lift
            // during cooldown. Never send the suffix of a cancelled action.
            if (earliest >= 0 && step->repeatExternal && run.ending)
                return endPass(unit, slot, now);
            if (earliest < 0 || step->repeatExternal) {
                if (earliest > now) {
                    run.index = position;
                    run.coolingDown = true;
                    run.due = earliest;
                    return true;
                }
                if (run.repeating())
                    run.nextExternal.insert(position, now + 1000);
                const auto target = step->shortcut;
                const auto execute = run.launch;
                const auto ticket = ++impl->serial;
                run.launchTicket = ticket;
                run.due = -1;
                if (!execute || !execute(target, ticket, now))
                    finishLaunch(ticket, false, now);
                return impl->running;
            }
        } else if (step->wheel != Wheel::None) {
            if (!impl->scroll(step->wheel))
                return false;
        } else if (step->codes.isEmpty()) {
            run.due = now + step->hold + step->pause;
            return true;
        } else {
            if (!impl->keys(source, step->codes, step->actuation != Actuation::Up))
                return false;
            if (step->actuation == Actuation::Tap) {
                if (step->hold > 0) {
                    run.tapping = true;
                    run.due = now + step->hold;
                    return true;
                }
                if (!impl->keys(source, step->codes, false))
                    return false;
            }
        }
    }
    if (!run.continueAfter(now, step ? step->pause : 0))
        impl->runs.remove(source);
    return true;
}

bool Dispatcher::advance(qint64 now)
{
    for (const auto &source : impl->runs.keys()) {
        const auto it = impl->runs.constFind(source);
        if (it != impl->runs.cend() && it->due >= 0 && it->due <= now && !play(source.first, source.second, now))
            return false;
    }
    return true;
}

qint64 Dispatcher::deadline() const
{
    qint64 next = -1;
    for (const auto &run : std::as_const(impl->runs))
        if (run.due >= 0 && (next < 0 || run.due < next))
            next = run.due;
    return next;
}

bool Dispatcher::playing(const QString &unit) const
{
    for (auto it = std::as_const(impl->runs).lowerBound({unit, 0});
         it != impl->runs.cend() && it.key().first == unit; ++it)
        if (it->direct == Wheel::None)
            return true;
    return false;
}

bool Dispatcher::cancelMacros(const QString &unit, const QString &namedOwner)
{
    return impl->release([&](const auto &source, const Run *run) {
        return source.first == namedOwner || (source.first == unit && run && run->direct == Wheel::None);
    });
}

bool Dispatcher::cancelAllMacros(const QString &namedOwner)
{
    return impl->release([&](const auto &source, const Run *run) {
        return source.first == namedOwner || (run && run->direct == Wheel::None);
    });
}

bool Dispatcher::release(const QString &unit)
{
    return impl->release([&](const auto &source, const Run *) { return source.first == unit; });
}

bool Dispatcher::releaseAll()
{
    return impl->release([](const auto &, const Run *) { return true; });
}

void Dispatcher::stop() { impl->shutdown(); }
QString Dispatcher::error() const { return impl->failure; }
}
