module;
#include <cstdint>

export module crosspoint.scriptwire;

// Both endpoints are built for the same host. Only these fixed-width
// records cross the worker pipes. Logs are never interpreted as commands.
export namespace crosspoint::wire
{
inline constexpr int maxCommands = 128, maxLog = 65536;
struct Event {
    std::int32_t number; // positive press, negative lift, zero deactivate
    std::uint32_t mouse;
    std::int64_t elapsed;
};
struct Reply {
    std::uint32_t count, logSize;
};
enum Kind : std::int32_t { Key = 1, Hid, Button, Wheel, Wait, Named, Relative };
enum MacroAction : std::int32_t { Play = 1, Hold, Lift, Abort };
enum Action : std::int32_t { Press = 1, Release, Tap };
inline constexpr bool validDelta(std::int64_t n) { return n >= -32767 && n <= 32767; }
struct Command {
    // Relative uses the two numeric slots as signed X and Y deltas.
    std::int32_t kind, action, value;
    std::int32_t dx() const { return action; }
    std::int32_t dy() const { return value; }
    char name[196]; // Up to 64 UTF-16 units encoded as UTF-8, plus terminator.
};
static_assert(sizeof(Command) == 208 && sizeof(Event) == 16 && sizeof(Reply) == 8);
}
