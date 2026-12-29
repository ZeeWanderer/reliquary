module;
#include <cstdint>
#include <cstddef>
#include <span>

export module multitap.wine;
import multitap.actions;

// Native x86-64 SteamInput006 only. The original library owns every
// interface pointer, callback, action lookup and WOW64 translation.
export namespace multitap::wine
{
using Entry = int32_t (*)(void *);
constexpr unsigned capacity = 8192;
enum Call { Controllers, Button, Stick, Session, Calls };
using native::Digital;
using native::Analog;
#pragma pack(push, 1)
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
template <typename T> struct Read {
    void *input;
    T *result;
    uint64_t handle, action;
};
#pragma pack(pop)
static_assert(sizeof(Digital) == 2 && sizeof(Analog) == 13);
static_assert(offsetof(List, handles) == 12 && offsetof(Remote, handle) == 12);
static_assert(sizeof(Read<Analog>) == 32);

// Only the private copy of the native table can change. Leave it entirely
// stock when the loaded entries differ from the launcher's observations.
bool attach(std::span<Entry> table, uintptr_t base, const char *layout, unsigned endpoint);
}
