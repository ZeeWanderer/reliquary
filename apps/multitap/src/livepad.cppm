module;
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <tuple>
#include <linux/input.h>

export module multitap.livepad;
import multitap.gamepad;

export namespace multitap::live
{
using Handle = std::uint64_t;
struct Controller {
    Handle handle = 0;
    unsigned session = 0;
    bool xbox360 = false;
    bool known = true;
    unsigned inputType = 0;
    bool operator==(const Controller &) const = default;
};

class Inventory {
    std::array<Controller, pad::limit> current{};
    pad::GuestHandles guests;
    std::size_t count = 0;

  public:
    std::span<const Controller> devices() const { return {current.data(), count}; }

    bool update(std::span<const Handle> handles, bool refresh, auto describe)
    {
        if (handles.size() > current.size()) return false;
        if (!refresh && std::ranges::equal(handles, devices(), {}, {}, &Controller::handle)) return true;
        for (std::size_t i = 0; i < handles.size(); ++i) {
            const auto id = handles[i];
            if (!id || std::find(handles.begin(), handles.begin() + i, id) != handles.begin() + i)
                return false;
        }
        for (std::size_t i = 0; i < handles.size(); ++i) {
            current[i] = describe(handles[i]);
            current[i].known = guests.identify(handles[i], current[i].session) && current[i].known;
        }
        count = handles.size();
        return true;
    }
};

// Steam may reorder handles on any frame. Never identify our output by
// its slot, and never mix an unknown pad back into itself.
class Router {
    std::array<Controller, pad::limit> baseline{}, previous{};
    Handle output = 0;
    pad::Mixer mixer;
    pad::Activity activity;
    unsigned generation = 0;
    bool existing;

  public:
    pad::Report report;
    explicit Router(bool useFirst = false) : existing(useFirst) {}
    bool hasOutput() const { return output != 0; }
    void pauseOutput()
    {
        // Keep the exact device identity. A different local Xbox pad is
        // never a substitute for the output we created.
        report = {.route = pad::Route::Recovering};
        activity = {};
        mixer = {};
        overrides = 0;
    }
    unsigned overrides = 0;
    void beforeCreation(std::span<const Controller> pads)
    {
        std::ranges::copy(pads.first(std::min(pads.size(), baseline.size())), baseline.begin());
    }

    bool identify(std::span<const Controller> pads)
    {
        if (pads.size() > pad::limit) return false;
        if (output) return std::ranges::any_of(pads, [this](const Controller &pad) {
            return pad.handle == output && pad.known && !pad.session && pad.xbox360;
        });
        Handle candidate = 0;
        for (const auto &pad : pads) {
            if (!pad.handle || !pad.known || pad.session || !pad.xbox360 ||
                std::ranges::find(baseline, pad.handle, &Controller::handle) != baseline.end()) continue;
            if (candidate) return false;
            candidate = pad.handle;
        }
        output = candidate;
        return true;
    }

    pad::State frame(std::span<const Controller> devices, const pad::Policy &policy,
                     bool focused, bool changed, auto read)
    {
        const bool first = output && !devices.empty() && devices.front().handle == output;
        pad::Report next;
        next.route = !existing && !output ? pad::Route::Starting : !existing && !first ? pad::Route::Reorder :
                     !focused ? pad::Route::Focus : pad::Route::Ready;
        next.ready = next.route == pad::Route::Ready;
        if (changed || !policy.testing || !next.ready) activity = {};
        unsigned active = 0, sampled = 0;
        overrides = 0;
        unsigned primaryButtons = 0, otherButtons = 0;
        std::array<pad::Source, pad::limit> sources{};
        for (const auto &pad : devices) {
            if (!pad.handle) continue;
            if (pad.handle == output) {
                next.outputSlot = next.controllers + 1;
                continue;
            }
            const auto index = next.controllers++;
            auto &entry = next.devices[index];
            entry.known = pad.known;
            entry.session = pad.session;
            entry.inputType = pad.inputType;
            if (index >= report.controllers || previous[index] != pad) {
                previous[index] = pad;
                entry.generation = ++generation;
                activity = {};
            } else entry.generation = report.devices[index].generation;
            if (!policy.permits(pad.known, pad.session)) continue;
            if (!next.ready || (!policy.enabled && !policy.testing)) continue;
            const auto state = read(pad.handle);
            ++sampled;
            if (policy.testing && state.active()) active |= 1u << index;
            if (!policy.enabled) continue;
            if (index == pad::destination) primaryButtons = state.pressed;
            else otherButtons |= state.pressed;
            entry.contributing = 1;
            sources[next.contributors++] = {pad.handle, state};
        }
        if (next.controllers != report.controllers) activity = {};
        if (policy.testing && sampled) {
            next.sampled = policy.testing;
            activity.observe(active, next);
            activity.write(next);
        }
        if (existing && !next.devices[pad::destination].contributing) {
            next.contributors = 0;
            for (auto &device : next.devices) device.contributing = 0;
        }
        report = next;
        // Preserve stick ownership even if a second player joins mid-move.
        const auto state = mixer.combine({sources.data(), next.contributors});
        if (existing && next.contributors > 1) {
            // The game's own poll can see a first-pad release before our next
            // sample. Another player holding the same button still owns it.
            overrides = otherButtons | (primaryButtons ^ state.pressed);
            for (unsigned axis = 0; axis < pad::sticks.size(); ++axis) {
                const auto owner = mixer.owner(axis);
                if (owner && owner != devices[pad::destination].handle)
                    overrides |= 1u << (pad::buttons.size() + axis);
            }
        }
        return state;
    }
    void sent() { activity = {}; }
};

// The game's bundled Xbox layout maps these controls to its 13 actions.
// Preserve whole sticks, invert Steam's upward Y for Linux, quantize once.
struct Controls {
    static constexpr std::array<unsigned short, 11> buttons{
        BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_START, BTN_SELECT, BTN_MODE, BTN_TL, BTN_TR, BTN_THUMBL, BTN_THUMBR};
    static constexpr std::array<unsigned short, 8> axes{
        ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y};
    std::array<int, 5> key{};
    std::array<int, 8> axis{};
    explicit Controls(pad::State state = {})
    {
        auto bit = [&](int i) { return int((state.pressed >> i) & 1); };
        key = {bit(4), bit(5), bit(6), bit(7), bit(10)};
        auto stick = [](float v) {
            return std::isfinite(v) ? int(std::lround(std::clamp(v, -1.f, 1.f) * 32767)) : 0;
        };
        axis = {stick(state.axes[0].x), stick(-state.axes[0].y),
                stick(state.axes[1].x), stick(-state.axes[1].y),
                bit(8) * 255, bit(9) * 255, bit(3) - bit(2), bit(1) - bit(0)};
    }
    bool operator==(const Controls &) const = default;

    // Send one synchronized change set. A button held by a second player
    // stays down even when its first owner disconnects.
    bool send(const Controls &next, auto submit)
    {
        if (*this == next) return true;
        input_event events[std::tuple_size_v<decltype(key)> + std::tuple_size_v<decltype(axis)> + 1]{};
        unsigned n = 0;
        for (unsigned i = 0; i < key.size(); ++i)
            if (key[i] != next.key[i]) events[n++] = {{}, EV_KEY, buttons[i], next.key[i]};
        for (unsigned i = 0; i < axis.size(); ++i)
            if (axis[i] != next.axis[i]) events[n++] = {{}, EV_ABS, axes[i], next.axis[i]};
        events[n++] = {{}, EV_SYN, SYN_REPORT, 0};
        if (!submit(std::span<const input_event>(events, n))) return false;
        *this = next;
        return true;
    }
};
}
