module;
#include <QFile>
#include <QList>
#include <QString>
#include <array>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <unistd.h>

module multitap.steam:client_p;
import :events_p;
import :interface_p;
import multitap.local;
import multitap.compatibility;

namespace multitap
{
// Linux x86-64 SteamClient019, SteamUser019 and SteamFriends015 use the
// versioned Steamworks interfaces. The client manager is private and has
// a runtime resolver in compatibility.cpp.
struct GameInfo {
    Id id;
    Number address;
    std::uint16_t port, query;
    Id lobby;
};
static_assert(sizeof(GameInfo) == 24);
constexpr int Immediate = 4;

class Client
{
    Interface client, user, friends, manager, remote, controllers;
    int pid = 0;
    int pipe = 0, handle = 0;
    bool (*next)(int, Callback *) = nullptr;
    void (*release)(int) = nullptr;

    Methods methods, orderMethods;

    bool availableApi(bool present, const char *api, const char *feature = "Session management")
    {
        if (!present) methods.issues.append({feature, api, "Interface unavailable"});
        return present;
    }

    void resolveSession(void *(*factory)(const char *, int *))
    {
        availableApi(next != nullptr, "Steam_BGetCallback");
        availableApi(release != nullptr, "Steam_FreeLastCallback");
        if (!methods.issues.isEmpty()) return;
        remote.object = client.call<void *>(12, handle, pipe, "STEAMREMOTEPLAY_INTERFACE_VERSION001");
        if (!availableApi(remote.object, "STEAMREMOTEPLAY_INTERFACE_VERSION001")) return;
        Interface engine{factory("CLIENTENGINE_INTERFACE_VERSION005", nullptr)};
        if (!availableApi(engine.object, "CLIENTENGINE_INTERFACE_VERSION005")) return;
        // Version 005 exposes GetIClientRemoteClientManager at 56. Only
        // the returned manager has an unversioned, shifting method table.
        manager.object = engine.call<void *>(56, pipe);
        methods = resolve(reinterpret_cast<void *>(factory), manager.object);
        support = methods.support();
        // The versioned engine returns a pipe-specific controller interface.
        // Do not initialize Steam Input, activate a layout or reset slots.
        controllers.object = engine.call<void *>(66, pipe);
        orderMethods = resolve(reinterpret_cast<void *>(factory), controllers.object, Service::Controllers);
        methods.issues.append(orderMethods.issues);
    }

  public:
    static unsigned controllerEndpoint(Number app) { return app; }
    Support support;
    const QList<ApiIssue> &issues() const { return methods.issues; }
    Id self = 0;
    bool retryable = false;
    QString problem;
    QString root;
    ~Client()
    {
        if (!pipe || local::registeredPid() != pid) return;
        if (handle) client.call<void>(4, pipe, handle);
        if (pipe) client.call<bool>(1, pipe);
    }

    bool open()
    {
#if !defined(__x86_64__) || !defined(__linux__)
        problem = "Steam hosting requires x86-64 Linux.";
        return false;
#endif
        root = local::steamRoot();
        pid = local::registeredPid();
        if (!pid) {
            retryable = true;
            problem = "Start Steam and sign in, then retry.";
            return false;
        }
        QFile image(root + "/linux64/steamclient.so");
        if (!image.open(QIODevice::ReadOnly)) {
            problem = "Could not open the native Steam client.";
            return false;
        }
        // Resolve the methods of the same mapped image even during an update.
        const auto path = QByteArray("/proc/self/fd/") + QByteArray::number(image.handle());
        void *lib = dlopen(path.constData(), RTLD_NOW | RTLD_LOCAL);
        problem = "Could not load Steam's Linux interfaces.";
        if (!lib) return false;
        const auto factory = reinterpret_cast<void *(*)(const char *, int *)>(dlsym(lib, "CreateInterface"));
        next = reinterpret_cast<decltype(next)>(dlsym(lib, "Steam_BGetCallback"));
        release = reinterpret_cast<decltype(release)>(dlsym(lib, "Steam_FreeLastCallback"));
        if (!availableApi(factory != nullptr, "CreateInterface", "Steam connection")) return false;
        client.object = factory("SteamClient019", nullptr);
        retryable = true;
        if (!availableApi(client.object, "SteamClient019", "Steam connection") || !(pipe = client.call<int>(0)))
            return false;
        problem = "Sign in to Steam and retry.";
        if (!(handle = client.call<int>(2, pipe))) return false;
        user.object = client.call<void *>(5, handle, pipe, "SteamUser019");
        friends.object = client.call<void *>(8, handle, pipe, "SteamFriends015");
        availableApi(user.object, "SteamUser019", "Steam connection");
        availableApi(friends.object, "SteamFriends015", "Friends list");
        if (!methods.issues.isEmpty()) {
            problem = "Could not load Steam's account interfaces.";
            return false;
        }
        if (!(self = user.call<Id>(2)) || !signedIn() || count() < 0)
            return false;

        resolveSession(factory);
        problem.clear();
        return true;
    }

    bool signedIn() const { return local::registeredPid() == pid && user.call<bool>(1) && user.call<Id>(2) == self; }
    int count() const { return friends.call<int>(3, Immediate); }
    Id at(int n) const { return friends.call<Id>(4, n, Immediate); }
    QString name(Id id) const { return QString::fromUtf8(friends.call<const char *>(7, id)).left(128); }
    QString alias(Id id) const { return QString::fromUtf8(friends.call<const char *>(11, id)).left(128); }
    int state(Id id) const { return friends.call<int>(6, id); }
    Id game(Id id) const
    {
        GameInfo info{};
        return friends.call<bool>(8, id, &info) ? info.id : 0;
    }
    bool deliver(Id id, const QString &link) const
    {
        return friends.call<bool>(65, id, link.toUtf8().constData());
    }
    // Both calls serialize a 32-bit AppID. A zero key can create a
    // different group from the one Steam looks up for the game overlay.
    Number group(Number app) const { return manager.call<Number>(methods[Group], app); }
    bool hasSessions() const { return remote.call<Number>(0) != 0; }
    bool canReadOrder() const { return orderMethods.has(OrderRevision) && orderMethods.has(ControllerAt); }
    bool canSwap() const { return canReadOrder() && orderMethods.has(SwapSlots) && methods.has(Moved); }
    SteamOrder order() const
    {
        SteamOrder result;
        if (!canReadOrder()) return result;
        result.revision = controllers.call<Number>(orderMethods[OrderRevision]);
        if (orderMethods.has(ControllerCount))
            result.connected = controllers.call<int>(orderMethods[ControllerCount]);
        unsigned seen = 0;
        for (unsigned i = 0; i < result.devices.size(); ++i) {
            auto &slot = result.devices[i];
            slot.controller = controllers.call<int>(orderMethods[ControllerAt], i);
            if (slot.controller == -1) continue;
            if (unsigned(slot.controller) >= result.devices.size() || (seen & (1u << slot.controller))) return {};
            seen |= 1u << slot.controller;
            if (orderMethods.has(SlotHandle)) slot.handle = controllers.call<Id>(orderMethods[SlotHandle], i);
        }
        if (orderMethods.has(PadDetails)) {
            // GetActualControllerDetails uses Steam's internal controller
            // type at byte 48, not the ISteamInput type. Keep no device IDs.
            for (unsigned i = 0; i < result.types.size(); ++i) {
                std::array<unsigned char, PadDetailsBytes> details{};
                if (!controllers.call<bool>(orderMethods[PadDetails], i, details.data()) || details[60] != 1)
                    continue;
                int type = 0;
                std::memcpy(&type, details.data() + 48, sizeof(type));
                result.types[i] = type > 0 ? type : -1;
            }
        }
        result.valid = result.revision == controllers.call<Number>(orderMethods[OrderRevision]);
        return result;
    }
    bool swap(Number revision, unsigned from, unsigned to) const
    {
        if (!canSwap() || !controllers.call<bool>(orderMethods[SwapSlots], revision, from, to)) return false;
        manager.call<void>(methods[Moved]);
        return true;
    }
    bool create(Number app) const { return manager.call<bool>(methods[Create], app); }
    void publish(Number id) const { manager.call<void>(methods[UpdateGroup], id); }
    // A private stream can exist before anyone joins. Use the public Remote
    // Play roster and cross-check both directions before trusting its identity.
    QList<Connection> sessions(Number group) const
    {
        QList<Connection> result;
        const auto count = remote.call<Number>(0);
        if (count > 1024) return result;
        for (Number i = 0; i < count; ++i) {
            const auto id = remote.call<Number>(1, int(i));
            if (!id) continue;
            const auto user = remote.call<Id>(2, id);
            if (user == self) continue;
            const auto player = manager.call<Player>(methods[StreamPlayer], id);
            if (!player.guest || player.group != group || player.user != user ||
                manager.call<Number>(methods[PlayerSession], player) != id)
                continue;
            int width = 0, height = 0;
            const bool displaying = remote.call<bool>(5, id, &width, &height) && width > 0 && height > 0;
            result.append({{id, player}, displaying});
        }
        return result;
    }
    Number available() const { return manager.call<Number>(methods[Available]); }
    void show(Number app) const { manager.call<void>(methods[Show], app); }
    bool invite(Player p, Number app) const
    {
        return methods.reversed[Invite] ? manager.call<bool>(methods[Invite], app, p)
                                        : manager.call<bool>(methods[Invite], p, app);
    }
    void cancel(Player p) const { manager.call<void>(methods[Cancel], p); }
    void stop(Number id) const { manager.call<void>(methods[Stop], id); }
    bool desktop() const { return manager.call<bool>(methods[DesktopEnabled]); }
    void desktop(bool on) const { manager.call<void>(methods[Desktop], on); }
    void input(Player p, int device, bool on) const
    {
        // GetPerUserInputSettings is in-process only. The helper receives
        // settings changes by callback and never calls that getter.
        constexpr std::array<Method, 3> inputs{Gamepad, Keyboard, Mouse};
        const auto method = inputs.at(device);
        if (methods.reversed[method]) manager.call<void>(methods[method], on, p);
        else manager.call<void>(methods[method], p, on);
    }
    template <typename F> void drain(F receive) const
    {
        if (!support.sessions) return;
        Callback event{};
        for (int i = 0; i < 256 && next(pipe, &event); ++i) {
            if (event.data && (event.user == 0 || event.user == handle)) receive(event);
            release(pipe);
        }
    }
};
}
