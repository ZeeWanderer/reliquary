module;
#include <QCryptographicHash>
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
import multitap.local;

namespace multitap
{
// Linux x86-64 SteamClient019, SteamUser019 and SteamFriends015 use the
// versioned Steamworks interfaces. The client manager is private and has
// its own independently reviewed layout. See tools/review.py.
struct GameInfo {
    Id id;
    Number address;
    std::uint16_t port, query;
    Id lobby;
};
static_assert(sizeof(GameInfo) == 24);
constexpr int Immediate = 4;

struct Interface {
    void *object = nullptr;

    template <typename R, typename... A> R call(int slot, A... args) const
    {
        using Function = R (*)(void *, A...);
        const auto entry = (*static_cast<void ***>(object))[slot];
        return reinterpret_cast<Function>(entry)(object, args...);
    }
};

class Client
{
    Interface client, user, friends, manager, remote;
    int pid = 0;
    int pipe = 0, handle = 0;
    bool (*next)(int, Callback *) = nullptr;
    void (*release)(int) = nullptr;

    // These positions come from independent file evidence for the exact
    // image below. Never search for a nearby slot when the build changes.
    enum Method {
        StreamPlayer = 7,
        Stop = 88,
        Create = 122,
        Group = 123,
        Available = 125,
        Invite = 126,
        Cancel = 127,
        DesktopEnabled = 129,
        Desktop = 130,
        PlayerSession = 131,
        Keyboard = 132,
        Mouse = 133,
        Gamepad = 134,
        UpdateGroup = 141,
        Show = 145
    };

  public:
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
        // Hash and load the same open file, even when Steam replaces it.
        QCryptographicHash digest(QCryptographicHash::Sha256);
        if (!digest.addData(&image) ||
            digest.result().toHex() != "76cae840045a5f374f955759dddca790542f94d3f7bc7c832879efd968f193d8") {
            problem = "This Steam build needs a compatibility review. Hosting is disabled.";
            return false;
        }
        const auto path = QByteArray("/proc/self/fd/") + QByteArray::number(image.handle());
        void *lib = dlopen(path.constData(), RTLD_NOW | RTLD_LOCAL);
        problem = "Could not load Steam's Linux interfaces.";
        if (!lib) return false;
        const auto factory = reinterpret_cast<void *(*)(const char *, int *)>(dlsym(lib, "CreateInterface"));
        next = reinterpret_cast<decltype(next)>(dlsym(lib, "Steam_BGetCallback"));
        release = reinterpret_cast<decltype(release)>(dlsym(lib, "Steam_FreeLastCallback"));
        if (!factory || !next || !release) return false;
        client.object = factory("SteamClient019", nullptr);
        retryable = true;
        if (!client.object || !(pipe = client.call<int>(0))) return false;
        problem = "Sign in to Steam and retry.";
        if (!(handle = client.call<int>(2, pipe))) return false;
        user.object = client.call<void *>(5, handle, pipe, "SteamUser019");
        friends.object = client.call<void *>(8, handle, pipe, "SteamFriends015");
        if (!user.object || !friends.object || !(self = user.call<Id>(2)) || !signedIn() || count() < 0)
            return false;

        retryable = false;
        problem = "Steam Remote Play is unavailable on this client.";
        remote.object = client.call<void *>(12, handle, pipe, "STEAMREMOTEPLAY_INTERFACE_VERSION001");
        if (!remote.object) return false;
        Interface engine{factory("CLIENTENGINE_INTERFACE_VERSION005", nullptr)};
        if (!engine.object) return false;
        manager.object = engine.call<void *>(56, pipe);
        if (!manager.object) return false;
        const auto methods = *static_cast<void ***>(manager.object);
        const auto type = static_cast<const char *const *>(methods[-1]);
        if (!type || !type[1] || std::strcmp(type[1], "29IClientRemoteClientManagerMap") != 0) return false;
        Dl_info origin{};
        if (!dladdr(reinterpret_cast<void *>(factory), &origin)) return false;
        for (int index : {StreamPlayer, Stop, Create, Group, Available, Invite, Cancel, DesktopEnabled,
                          Desktop, PlayerSession, Keyboard, Mouse, Gamepad, UpdateGroup, Show}) {
            Dl_info entry{};
            if (!dladdr(methods[index], &entry) || entry.dli_fbase != origin.dli_fbase) return false;
        }
        retryable = true;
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
    Number group(Number app) const { return manager.call<Number>(Group, app); }
    bool create(Number app) const { return manager.call<bool>(Create, app); }
    void publish(Number id) const { manager.call<void>(UpdateGroup, id); }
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
            const auto player = manager.call<Player>(StreamPlayer, id);
            if (!player.guest || player.group != group || player.user != user ||
                manager.call<Number>(PlayerSession, player) != id)
                continue;
            int width = 0, height = 0;
            const bool displaying = remote.call<bool>(5, id, &width, &height) && width > 0 && height > 0;
            result.append({{id, player}, displaying});
        }
        return result;
    }
    Number available(Number id) const { return manager.call<Number>(Available, id); }
    void show(Number app) const { manager.call<void>(Show, app); }
    bool invite(Player p, Number app) const { return manager.call<bool>(Invite, p, app); }
    void cancel(Player p) const { manager.call<void>(Cancel, p); }
    void stop(Number id) const { manager.call<void>(Stop, id); }
    bool desktop() const { return manager.call<bool>(DesktopEnabled); }
    void desktop(bool on) const { manager.call<void>(Desktop, on); }
    void input(Player p, int device, bool on) const
    {
        // GetPerUserInputSettings is in-process only. The helper receives
        // settings changes by callback and never calls that getter.
        constexpr std::array<int, 3> methods{Gamepad, Keyboard, Mouse};
        manager.call<void>(methods.at(device), p, on);
    }
    template <typename F> void drain(F receive) const
    {
        Callback event{};
        for (int i = 0; i < 256 && next(pipe, &event); ++i) {
            if (event.data && (event.user == 0 || event.user == handle)) receive(event);
            release(pipe);
        }
    }
};
}
