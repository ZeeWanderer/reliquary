module;
#include <QByteArray>
#include <QList>
#include <QSet>
#include <QString>
#include <array>
#include <cstdint>

export module multitap.compatibility;

export namespace multitap
{
// Symbolic keys, never positions in the Steam interface.
enum Method {
    StreamPlayer, Stop, Create, Group, Available, Invite, Cancel, DesktopEnabled,
    Desktop, PlayerSession, Keyboard, Mouse, Gamepad, UpdateGroup, Show, Moved,
    OrderRevision, ControllerAt, ControllerCount, SwapSlots, SlotHandle, PadDetails, MethodCount
};
enum class Service { RemotePlay, Controllers };
constexpr int PadDetailsBytes = 84;

struct Support {
    bool sessions = false, desktop = false, create = false, overlay = false, publish = false;
    int devices = 0;
    static constexpr Support full() { return {true, true, true, true, true, 7}; }
};

// Only fixed descriptions leave the resolver. Never include native addresses,
// Steam's own error text or data from the current session.
struct ApiIssue {
    QString feature, api, reason;
};

struct Methods {
    std::array<int, MethodCount> positions;
    std::array<bool, MethodCount> reversed{};
    QList<ApiIssue> issues;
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

Methods classify(const QList<Wrapper> &table, Service service = Service::RemotePlay);
Methods resolve(void *factory, void *manager, Service service = Service::RemotePlay);
}
