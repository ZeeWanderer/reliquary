module;
#include <QByteArray>
#include <QList>
#include <QSet>
#include <array>
#include <cstdint>

export module multitap.compatibility;

export namespace multitap
{
// Symbolic keys, never positions in the Steam interface.
enum Method {
    StreamPlayer, Stop, Create, Group, Available, Invite, Cancel, DesktopEnabled,
    Desktop, PlayerSession, Keyboard, Mouse, Gamepad, UpdateGroup, Show, MethodCount
};

struct Support {
    bool sessions = false, desktop = false, create = false, overlay = false, publish = false;
    int devices = 0;
    static constexpr Support full() { return {true, true, true, true, true, 7}; }
};

struct Methods {
    std::array<int, MethodCount> positions;
    std::array<bool, MethodCount> reversed{};
    Methods() { positions.fill(-1); }
    bool has(Method m) const { return positions[m] >= 0; }
    int operator[](Method m) const { return positions[m]; }
    Support support() const;
};

// All observations belong to a single, bounded client wrapper. A reference
// seen only once is still a collision if another wrapper claims that name.
struct Wrapper {
    QSet<QByteArray> names, repeats;
    bool scoped = false;
    std::uintptr_t dispatch = 0, writer = 0;
    QList<int> writes, reads;
};

Methods classify(const QList<Wrapper> &table);
Methods resolve(void *factory, void *manager);
}
