module;
#include <cstdint>
#include <cstddef>
#include <span>

export module multitap.wine;

// Native x86-64 SteamInput006 only. The original library owns every
// interface pointer, callback, action lookup and WOW64 translation.
export namespace multitap::wine
{
using Entry = int32_t (*)(void *);
constexpr unsigned capacity = 8192;
enum Call { Controllers, Button, Stick, Session, ButtonName, StickName, Calls };
#pragma pack(push, 1)
struct Digital {
    int8_t bState, bActive;
};
struct Analog {
    uint32_t eMode;
    float x, y;
    int8_t bActive;
};
struct List {
    void *input;
    int32_t count;
    uint64_t *handles;
};
struct Remote {
    void *input;
    uint32_t session;
    uint64_t handle;
};
struct Name {
    void *input;
    uint64_t action;
    const char *name;
};
template <typename T> struct Read {
    void *input;
    T *result;
    uint64_t handle, action;
};
#pragma pack(pop)
static_assert(sizeof(Digital) == 2 && sizeof(Analog) == 13);
static_assert(offsetof(List, handles) == 12 && offsetof(Remote, handle) == 12);
static_assert(offsetof(Name, name) == 16 && sizeof(Read<Analog>) == 32);

// Only the private copy of the native table can change. Leave it entirely
// stock when the loaded entries differ from the launcher's observations.
bool attach(std::span<Entry> table, uintptr_t base, const char *layout, unsigned endpoint);
}
