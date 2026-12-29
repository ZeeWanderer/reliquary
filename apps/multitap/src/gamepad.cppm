module;
#include <array>
#include <cstdint>
#include <span>

export module multitap.gamepad;

export namespace multitap::pad
{
constexpr int limit = 16;
// Keep the legacy debugger experiment isolated from ordinary controller support.
constexpr unsigned trialApp = 3884860;
constexpr auto trialExecutable = "TheWolfAmongUsRemastered.exe";
enum class Worker { None, Check, Virtual, First };
// Physical controls used by the demo and the optional Xbox conversion.
// Game-facing Steam Input reads carry their own opaque action handles.
constexpr std::array<const char *, 11> buttons{
    "dpad_up", "dpad_down", "dpad_left", "dpad_right", "button_a", "button_b",
    "button_x", "button_y", "LTRIGGER", "RTRIGGER", "button_menu"};
constexpr std::array<const char *, 2> sticks{"move", "point"};
constexpr unsigned destination = 0;
// The low four bits on a physical pad are up, down, left, right.
// Opaque game action handles have no such ordering.
constexpr unsigned resolveDirections(unsigned buttons)
{
    if ((buttons & 3u) == 3u) buttons &= ~3u;
    if ((buttons & 12u) == 12u) buttons &= ~12u;
    return buttons;
}
struct Stick {
    float x = 0, y = 0;
    bool active() const;
};
struct State {
    unsigned pressed = 0;
    Stick axes[2]{};
    bool active() const;
};
struct Source {
    uint64_t handle = 0;
    State state;
};

class Mixer {
    uint64_t owners[2]{};
  public:
    State combine(std::span<const Source> inputs);
    uint64_t owner(unsigned axis) const { return owners[axis]; }
};

// Steam keeps a controller's handle across reconnects. A zero session on
// a known guest is ambiguous even after it disappeared from the list.
class GuestHandles {
    // A session can see many more replacements than simultaneous pads.
    // Never evict a guest and subsequently misclassify it as local.
    std::array<uint64_t, 16 * limit> guests{};
    unsigned count = 0;
    bool saturated = false;
  public:
    bool identify(uint64_t handle, unsigned session);
};

struct Policy {
    int64_t sent = 0;
    unsigned enabled = 0;
    unsigned sessions[limit]{};
    // Nonzero identifies a single timed check, including back-to-back checks.
    unsigned testing = 0;
    // A temporary exclusive handoff is bound to both identities, never
    // to a slot that could change occupant. Zero restores ordinary play.
    unsigned primary = 0, driver = 0;
    bool allows(unsigned session) const;
    bool permits(bool known, unsigned session) const
    {
        return known && (!session || allows(session));
    }
    bool operator==(const Policy &) const = default;
};
struct Device {
    // All pulse flags are nonzero activity for older readers of this packet.
    enum Pulse : unsigned { Input = 1, Solo = 2, WithHost = 4 };
    // Session zero identifies a local controller only on a successful query.
    unsigned session = 0, known = 0, contributing = 0, active = 0;
    // Disambiguate multiple pads on one session without sending their handles.
    unsigned generation = 0;
    unsigned inputType = 0;
    // The order of native handles is independent of Steam's emulated slots.
    // Positive numbers are one-based and require a round trip in both APIs.
    enum : int { NotChecked = -2, Unverified = -1, Unassigned = 0 };
    int gamepadSlot = NotChecked;
    // A callback can show activity. Only the game-facing adapter can
    // establish that a peer changed the result returned to player one.
    enum Native : unsigned { Sampled = 1, Returned = 2 };
    unsigned nativeSample = 0;
    bool operator==(const Device &) const = default;
};
enum class Route : unsigned { Launcher, Starting, AwaitFocus, Focus, Reorder, Ready, Applied, AppliedInTest, Recovering };
struct Report {
    Route route = Route::Launcher;
    unsigned controllers = 0, contributors = 0, ready = 0;
    unsigned sampled = 0, peak = 0;
    // One-based Steam Input position. The virtual output is never a source.
    unsigned outputSlot = 0;
    unsigned returned = 0, driver = 0;
    Device devices[limit]{};
    bool operator==(const Report &) const = default;
};

// Activity lights latch short taps between replies. The peak counts only
// sources active in one poll, never the union of those latched taps.
struct Activity {
    unsigned pulses = 0, peak = 0, solo = 0, withHost = 0;
    void observe(unsigned mask, const Report &report);
    void write(Report &report) const;
};

// The reply contains controller order, session membership and a test pulse.
// No raw input, account identifiers or device handles cross this channel.
struct Channel {
    int fd = -1;
    Channel() = default;
    Channel(const Channel &) = delete;
    ~Channel();
    void close();
};
class Host {
    Channel listener, peer, lifetime;
    int owner = 0;
    int64_t lastSeen = 0, accepted = 0;
    Policy desired;
    uint64_t revision = 0;
  public:
    Report report;
    // Discovery belongs to the game, even when it stops polling on focus loss.
    bool detected = false;
    bool instanceEnded() const;
    int openPair();
    void reset();
    bool publish(unsigned app, Policy policy);
};
class Client {
    Channel peer;
    Policy policy;
    uint64_t revision = 0;
    int64_t nextAttempt = 0;
    bool update = false, revised = false;
  public:
    Client() = default;
    explicit Client(int descriptor) { peer.fd = descriptor; }
    Policy poll(unsigned app);
    bool pending() const { return update; }
    bool changed() const { return update && revised; }
    void respond(const Report &report);
    bool current() const;
};
}
