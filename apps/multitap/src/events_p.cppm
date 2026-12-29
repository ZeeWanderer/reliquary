module;
#include <cstddef>
#include <cstdint>
#include <array>
module multitap.steam:events_p;

namespace multitap
{
using Id = std::uint64_t;
using Number = std::uint32_t;

// Steam's emulated slots and the game's native action handles are separate.
// Handles are used only for change detection and never leave the helper.
struct SteamOrder {
    struct Slot {
        int controller = -1;
        Id handle = 0;
        bool operator==(const Slot &) const = default;
    };
    std::array<Slot, 16> devices{};
    // Indexed by physical controller, including those with no gamepad slot.
    std::array<int, 16> types{};
    Number revision = 0;
    int connected = -1;
    bool valid = false;
    bool operator==(const SteamOrder &) const = default;
};

#pragma pack(push, 1)
struct Player {
    Id user = 0;
    Number guest = 0, group = 0;
    Id reserved[2]{};
    Number flags = 0;
};
#pragma pack(pop)
static_assert(sizeof(Player) == 36);
struct Callback {
    int user, kind;
    const char *data;
    int bytes;
};
struct InviteResult {
    Player player;
    int result;
    Id game;
    char url[1024];
};
struct Stream {
    Number session;
    Player player;
};
struct Connection {
    Stream stream;
    bool displaying;
};
struct InputSettings {
    Player player;
    std::uint8_t keyboard, mouse, controller;
};
struct Joined {
    std::uint8_t prefix[16];
    Player player;
};
static_assert(sizeof(InputSettings) == 39 && sizeof(Joined) == 52);
static_assert(sizeof(InviteResult) == 1072 && offsetof(InviteResult, url) == 48 && sizeof(Stream) == 40);
constexpr Id GuestLink = 0x0110000100000000ULL;
}
