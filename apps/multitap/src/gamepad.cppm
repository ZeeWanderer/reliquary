module;
#include <array>
#include <cstdint>
#include <span>

export module multitap.gamepad;

export namespace multitap::pad
{
constexpr int limit = 16;
// A title selects an action manifest and the controller it consumes.
// This is independent of the installed Proton build and Wine table order.
struct GameProfile {
    unsigned app, destination;
    std::array<const char *, 11> buttons;
    std::array<const char *, 2> sticks;
};
constexpr GameProfile wolf{
    3884860, 0,
    {"dpad_up", "dpad_down", "dpad_left", "dpad_right", "button_a", "button_b",
     "button_x", "button_y", "LTRIGGER", "RTRIGGER", "button_menu"},
    {"move", "point"}
};
struct Stick {
    float x = 0, y = 0;
};
struct State {
    unsigned pressed = 0;
    Stick axes[2]{};
};
struct Source {
    uint64_t handle = 0;
    State state;
};

class Mixer {
    uint64_t owners[2]{};
  public:
    State combine(std::span<const Source> inputs);
};

struct Policy {
    int64_t sent = 0;
    unsigned enabled = 0;
    unsigned sessions[limit]{};
    bool allows(unsigned session) const;
    bool operator==(const Policy &) const = default;
};
struct Report {
    unsigned controllers = 0, contributors = 0;
    bool operator==(const Report &) const = default;
};

// Policy travels to the game, counts travel back. The socket carries no
// input events, account identifiers or access to the helper protocol.
struct Channel {
    int fd = -1;
    Channel() = default;
    Channel(const Channel &) = delete;
    ~Channel();
    void close();
};
class Host {
    Channel listener, peer;
    int64_t lastSeen = 0, accepted = 0;
  public:
    Report report;
    // Discovery belongs to the game, even when it stops polling on focus loss.
    bool detected = false;
    void reset();
    bool publish(unsigned app, Policy policy);
};
class Client {
    Channel peer;
    Policy policy;
    int64_t nextAttempt = 0;
    bool update = false;
  public:
    Policy poll(unsigned app);
    void respond(Report report);
    bool current() const;
};
}
