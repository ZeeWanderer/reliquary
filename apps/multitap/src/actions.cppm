module;
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

export module multitap.actions;
import multitap.gamepad;

export namespace multitap::native
{
// The SteamInput006 callback and the game's action reads use the same
// packed values. Only the transport knows how to obtain another sample.
#pragma pack(push, 1)
struct Digital { uint8_t pressed, active; };
struct Analog { uint32_t mode; float x, y; uint8_t active; };
#pragma pack(pop)
static_assert(sizeof(Digital) == 2 && sizeof(Analog) == 13);

constexpr unsigned joystick = 6, trigger = 10;
inline bool valid(Digital a) { return a.active == 1 && a.pressed <= 1; }
inline bool valid(Analog a)
{
    if (a.active != 1) return false;
    if (a.mode == trigger) return a.x >= 0 && a.x <= 1 && a.y == 0;
    return a.mode == joystick && std::abs(a.x) <= 1 && std::abs(a.y) <= 1;
}
inline bool moving(Digital a) { return a.pressed; }
inline bool moving(Analog a) { return a.mode == trigger ? a.x > 0 : pad::Stick{a.x, a.y}.active(); }
inline bool compatible(Digital, Digital peer) { return valid(peer); }
inline bool compatible(Analog original, Analog peer) { return valid(peer) && original.mode == peer.mode; }

struct Samples {
    unsigned sampled = 0, activity = 0, changed = 0;
    bool handed = false;
};

// Bind the roster and permission mask together for one read. Positions
// refer to the current native list, independently of emulated gamepad slots.
struct Sources {
    std::span<const uint64_t> handles;
    unsigned allowed;
    bool sharing, testing;
    unsigned driver; // One-based exclusive handoff, zero for ordinary reads.
};

class ActionMixer {
    // Steam supplies opaque handles, including identical numbers across
    // action kinds. Only a held joystick needs storage between reads.
    struct Owner { uint64_t action = 0, handle = 0; };
    std::array<Owner, 64> owners{};
    unsigned replacement = 0;

    struct Button {
        unsigned peers = 0;
        void observe(unsigned i, uint64_t, Digital a)
        {
            if (i && a.pressed) peers |= 1u << i;
        }
        unsigned apply(Digital &original) const
        {
            if (!valid(original) || original.pressed || !peers) return 0;
            original.pressed = 1;
            return peers;
        }
    };
    struct Axis {
        Owner *owner;
        uint64_t action, winner = 0;
        unsigned mode, source = 0;
        float strength = 0;
        Analog best{};
        void observe(unsigned i, uint64_t handle, Analog a)
        {
            if (a.mode != mode || !moving(a)) return;
            const auto held = mode == joystick && owner->action == action ? owner->handle : 0;
            const float amount = a.x * a.x + a.y * a.y;
            if ((held && winner == held) || (handle != held && amount <= strength)) return;
            winner = handle;
            source = i;
            strength = amount;
            best = a;
        }
        unsigned apply(Analog &original) const
        {
            if (mode == joystick && winner) *owner = {action, winner};
            else if (owner->action == action) *owner = {};
            if (!source || (original.x == best.x && original.y == best.y)) return 0;
            original = best;
            return 1u << source;
        }
    };
    Button prepare(uint64_t, Digital) { return {}; }
    Axis prepare(uint64_t action, Analog original)
    {
        Owner *entry = nullptr;
        for (auto &item : owners) {
            if (item.action == action) { entry = &item; break; }
            if (!item.action && !entry) entry = &item;
        }
        if (!entry) entry = &owners[replacement++ % owners.size()];
        return {entry, action, 0, valid(original) ? original.mode : 0};
    }

  public:
    // Reset on any identity, permission or routing change. A diagnostic
    // check alone must never interrupt an ongoing hold.
    template<typename T>
    Samples read(Sources sources, uint64_t action, T &original, auto peer, auto current)
    {
        if (!action || sources.handles.empty() || sources.handles.size() > pad::limit) return {};
        const bool route = (sources.allowed & 1) && (sources.sharing || sources.driver);
        if (!route && !sources.testing) return {};
        auto mix = prepare(action, original);
        Samples result;
        T handoff{};
        bool found = false;
        for (unsigned i = 0; i < sources.handles.size(); ++i) {
            const auto bit = 1u << i;
            if (!(sources.allowed & bit)) continue;
            if (sources.driver && !sources.testing && sources.driver != i + 1) continue;
            T sample = original;
            if (i && !peer(sources.handles[i], action, sample)) continue;
            if (sources.driver == i + 1 && i) {
                handoff = sample;
                found = true;
            }
            if (!valid(sample)) continue;
            result.sampled |= bit;
            if (moving(sample)) result.activity |= bit;
            if (sources.sharing) mix.observe(i, sources.handles[i], sample);
        }
        if (!current()) return {};
        if (route && sources.driver) {
            // An inactive action on the driver must silence the original
            // button. Never pass a malformed value on to the game.
            if (found && valid(original)) {
                result.handed = compatible(original, handoff);
                original = result.handed ? handoff : T{};
            }
        } else if (route) result.changed = mix.apply(original);
        return result;
    }
};
}
