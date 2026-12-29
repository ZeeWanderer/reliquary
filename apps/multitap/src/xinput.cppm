module;
#include <algorithm>
#include <array>
#include <cstdint>

export module multitap.xinput;
import multitap.gamepad;

// Offline XInputGetState contract. A platform reader supplies original
// samples, verified slot assignments and an expiring authorization check.
// Never enumerate, create or reorder a controller here.
export namespace multitap::xinput
{
struct Stick {
    int16_t x = 0, y = 0;
    bool operator==(const Stick &) const = default;
    uint32_t magnitudeSquared() const { return uint32_t(x * x) + uint32_t(y * y); }
};
struct Gamepad {
    uint16_t buttons = 0;
    uint8_t triggers[2]{};
    Stick sticks[2]{};
    bool operator==(const Gamepad &) const = default;
};
struct State {
    uint32_t packet = 0;
    Gamepad pad;
    bool operator==(const State &) const = default;
};
static_assert(sizeof(Gamepad) == 12 && sizeof(State) == 16);

struct Assignment {
    uint64_t handle = 0;
    int reverseIndex = -1;
    unsigned session = 0, generation = 0;
    bool known = false;
    bool operator==(const Assignment &) const = default;
};

struct Snapshot {
    // A single selected family prevents double delivery in mixed-API games.
    enum class Family { Unknown, Native, XInput };
    Family selected = Family::Unknown;
    uint64_t game = 0, revision = 0;
    bool focused = false;
    pad::Policy policy;
    std::array<Assignment, 4> slots{};

    bool eligible(unsigned index) const
    {
        const auto &a = slots[index];
        if (!a.handle || !a.generation || a.reverseIndex != int(index) ||
            !policy.permits(a.known, a.session)) return false;
        for (unsigned i = 0; i < slots.size(); ++i)
            if (i != index && slots[i].handle == a.handle) return false;
        return true;
    }
};

class Primary {
    uint64_t game = 0;
    Assignment destination, owners[2];
    State previous;
    bool combining = false;

  public:
    // Never change an error result or query any peer for a secondary slot.
    // current() rechecks game instance, order, focus, permissions and expiry.
    // read() must read an original state, never a previous combined value.
    uint32_t poll(unsigned index, uint32_t status, State &original, const Snapshot &snapshot,
                  auto current, auto read)
    {
        if (index != 0) return status;
        if (status || !snapshot.game || !snapshot.revision || !snapshot.focused ||
            snapshot.selected != Snapshot::Family::XInput || !snapshot.policy.enabled ||
            !snapshot.eligible(0) || !current(snapshot.game, snapshot.revision)) {
            *this = {};
            return status;
        }
        if (game != snapshot.game || destination != snapshot.slots[0]) {
            *this = {};
            game = snapshot.game;
            destination = snapshot.slots[0];
        }
        Gamepad merged = original.pad;
        // Keep the primary's exact samples (including drift) for untouched
        // controls. Reserved bits and packet numbers never come from peers.
        constexpr uint32_t deadzone[] = {7849, 8689};
        uint32_t strength[2]{};
        Assignment winners[2]{};
        bool received = false;
        for (unsigned i = 0; i < snapshot.slots.size(); ++i) {
            State sample = original;
            if (i) {
                if (!snapshot.eligible(i)) continue;
                if (!current(snapshot.game, snapshot.revision)) {
                    *this = {};
                    return status;
                }
                if (read(i, sample) != 0) continue;
                received = true;
                merged.buttons |= sample.pad.buttons & 0xf3ffu;
            }
            for (unsigned axis = 0; axis < 2; ++axis) {
                merged.triggers[axis] = std::max(merged.triggers[axis], sample.pad.triggers[axis]);
                const auto stick = sample.pad.sticks[axis];
                const auto amount = stick.magnitudeSquared();
                if (amount <= deadzone[axis] * deadzone[axis]) continue;
                const auto &device = snapshot.slots[i];
                if (device != owners[axis] && (amount <= strength[axis] ||
                    (strength[axis] && winners[axis] == owners[axis]))) continue;
                winners[axis] = device;
                strength[axis] = amount;
                merged.sticks[axis] = stick;
            }
        }
        if (!current(snapshot.game, snapshot.revision)) {
            *this = {};
            return status;
        }
        std::copy_n(winners, 2, owners);
        if (received) merged.buttons = pad::resolveDirections(merged.buttons);
        // After the first guest change, keep a logical packet counter for
        // this primary. A release must be visible even if its raw packet
        // happens to match the last number returned to the game.
        if (combining) {
            original.packet = previous.packet + uint32_t(previous.pad != merged);
        } else if (merged != original.pad) {
            combining = true;
            ++original.packet;
        }
        original.pad = merged;
        previous = original;
        return status;
    }
};
}
