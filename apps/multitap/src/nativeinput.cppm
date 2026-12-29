module;
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

export module multitap.nativeinput;
export import multitap.actions;
import multitap.gamepad;
import multitap.livepad;

export namespace multitap::native
{
using live::Handle;

// Linux SteamInput006. These callbacks run synchronously inside RunFrame.
// The callback pointer and all state belong to the timed reader process.
#pragma pack(push, 1)
struct ActionEvent {
    Handle controller;
    uint32_t kind;
    Handle action;
    union { Analog analog; Digital digital; };
};
#pragma pack(pop)
static_assert(offsetof(ActionEvent, action) == 12 && offsetof(ActionEvent, digital) == 20 &&
              sizeof(ActionEvent) == 33);

struct Context {
    Handle set = 0;
    std::array<Handle, 16> layers{};
    int count = 0;
    bool valid() const { return set && unsigned(count) <= layers.size(); }
    bool operator==(const Context &) const = default;
};

// The SDK allows up to 256 digital and 24 analog actions per controller.
// Keep just the identity and down/up transition until the post-frame roster
// and its current permissions have been checked. Never store axis values.
class Events {
    struct Change {
        Handle controller, action;
        bool analog, active, down;
    };
    std::array<Change, (256 + 24) * pad::limit> pending;
    unsigned size = 0;
    bool overflow = false;
    friend class Check;
  public:
    void begin() { size = 0; overflow = false; }
    void observe(const ActionEvent &event)
    {
        if (!event.controller || !event.action || event.kind > 1) return;
        if (size == pending.size()) {
            overflow = true;
            return;
        }
        bool active = false, down = false;
        if (event.kind == 0) {
            active = valid(event.digital);
            down = active && moving(event.digital);
        } else {
            const auto &a = event.analog;
            active = valid(a);
            down = active && moving(a);
        }
        pending[size++] = {event.controller, event.action, event.kind == 1, active, down};
    }
};

int verifiedSlot(Handle device, int index, auto reverse)
{
    if (!device) return pad::Device::Unverified;
    if (index == -1) return pad::Device::Unassigned;
    if (unsigned(index) >= pad::limit || reverse(index) != device) return pad::Device::Unverified;
    return index + 1;
}

// A check observes Steam's action changes on its own pipe. It cannot
// generate input, change layouts or establish a game's consumption path.
class Check {
    template<unsigned Capacity> struct Held {
        Handle actions[Capacity];
        unsigned count = 0;
        bool update(Handle id, bool down)
        {
            unsigned i = 0;
            while (i < count && actions[i] != id) ++i;
            if (i != count) {
                if (!down) actions[i] = actions[--count];
            } else if (down) {
                if (count == Capacity) return false;
                actions[count++] = id;
            }
            return true;
        }
    };
    struct Source {
        live::Controller device;
        Context context;
        Held<256> buttons;
        Held<24> axes;
        void release() { buttons.count = axes.count = 0; }
    };
    std::array<Source, pad::limit> sources;
    unsigned generation = 0;
    pad::Activity activity;

  public:
    Events events;
    pad::Report report;

    void frame(std::span<const live::Controller> devices, const pad::Policy &policy,
               bool focused, bool refresh, bool changed, auto describe)
    {
        pad::Report next;
        if (devices.size() > pad::limit) {
            activity = {};
            report = {};
            return;
        }
        const bool listening = focused && !policy.enabled && policy.testing && !events.overflow;
        if (changed || devices.size() != report.controllers || !listening) activity = {};
        unsigned allowed = 0, held = 0;
        for (const auto &device : devices) {
            const auto i = next.controllers++;
            auto &s = sources[i];
            auto &d = next.devices[i];
            const auto &old = report.devices[i];
            const bool replaced = i >= report.controllers || device != s.device;
            d.known = device.known;
            d.session = device.session;
            d.inputType = device.inputType;
            d.generation = replaced ? ++generation : old.generation;
            d.gamepadSlot = old.gamepadSlot;
            if (replaced) {
                s.device = device;
                activity = {};
            }
            const bool permitted = policy.permits(device.known, device.session);
            if (replaced || refresh || changed) {
                Context context;
                d.gamepadSlot = describe(device.handle, context, permitted);
                if (s.context != context) s.release();
                s.context = context;
            }
            if (!listening || !permitted || !s.context.valid() || replaced || changed ||
                d.gamepadSlot != old.gamepadSlot) {
                s.release();
                if (d.gamepadSlot != old.gamepadSlot) activity = {};
            }
            if (!listening || !permitted || !s.context.valid()) continue;
            allowed |= 1u << i;
            if (s.axes.count || s.buttons.count) held |= 1u << i;
        }
        if (listening) {
            for (unsigned n = 0; n < events.size; ++n) {
                const auto &change = events.pending[n];
                for (unsigned i = 0; i < next.controllers; ++i) {
                    auto &s = sources[i];
                    if (change.controller != s.device.handle || !(allowed & (1u << i))) continue;
                    auto &d = next.devices[i];
                    if (change.active) d.nativeSample = pad::Device::Sampled;
                    if (!(change.analog ? s.axes.update(change.action, change.down) :
                                          s.buttons.update(change.action, change.down))) {
                        s.release();
                        allowed &= ~(1u << i);
                    }
                    if (s.axes.count || s.buttons.count) held |= 1u << i;
                    else held &= ~(1u << i);
                    if (change.down) activity.observe(held, next);
                    break;
                }
            }
            activity.observe(held, next);
            for (unsigned i = 0; i < next.controllers; ++i) {
                auto &d = next.devices[i];
                if ((allowed & (1u << i)) && (d.nativeSample || (held & (1u << i)) ||
                    (!changed && d.generation == report.devices[i].generation && report.devices[i].nativeSample))) {
                    d.nativeSample = pad::Device::Sampled;
                    next.sampled = policy.testing;
                }
            }
        }
        next.route = !focused ? pad::Route::Focus : allowed ? pad::Route::Ready : pad::Route::Starting;
        next.ready = allowed != 0;
        activity.write(next);
        report = next;
    }
    void sent() { activity = {}; }
};
}
