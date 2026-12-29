module;
#include <QCoreApplication>
#include <QFileInfo>
#include <QLibrary>
#include <QList>
#include <QString>
#include <array>
#include <memory>

module multitap.direct;

namespace multitap::lab {
namespace {
// Public Steamworks flat exports, selected only for an explicit live run.
#pragma pack(push, 4)
struct Callback {
    int user, id;
    unsigned char *data;
    int bytes;
};
#pragma pack(pop)

class Steam final : public Source {
    QLibrary sdk;
    bool initialized = false;
    void *remote = nullptr;
    int pipe = 0;
    qint64 nextScan = 0;

    int (*init)(char (*)[1024]);
    void (*shutdown)();
    void (*dispatch)();
    int (*getPipe)();
    void (*frame)(int);
    bool (*next)(int, Callback *);
    void (*release)(int);
    void *(*getRemote)();
    quint32 (*count)(void *);
    quint32 (*session)(void *, int);
    bool (*together)(void *, quint32);
    bool (*begin)(void *);
    void (*finish)(void *);
    quint32 (*input)(void *, Input *, quint32);

    template<typename T> bool bind(T &fn, const char *name) {
        fn = reinterpret_cast<T>(sdk.resolve(name));
        if (!fn) qWarning("Missing Steamworks export %s", name);
        return fn != nullptr;
    }

public:
    ~Steam() override {
        if (initialized) shutdown();
    }
    bool open(const QString &path) {
        if (!QFileInfo(path).isAbsolute() || !QFileInfo(path).isFile()) return false;
        sdk.setFileName(path);
        if (!(sdk.load() &&
              bind(init, "SteamAPI_InitFlat") &&
              bind(shutdown, "SteamAPI_Shutdown") &&
              bind(dispatch, "SteamAPI_ManualDispatch_Init") &&
              bind(getPipe, "SteamAPI_GetHSteamPipe") &&
              bind(frame, "SteamAPI_ManualDispatch_RunFrame") &&
              bind(next, "SteamAPI_ManualDispatch_GetNextCallback") &&
              bind(release, "SteamAPI_ManualDispatch_FreeLastCallback") &&
              bind(getRemote, "SteamAPI_SteamRemotePlay_v004") &&
              bind(count, "SteamAPI_ISteamRemotePlay_GetSessionCount") &&
              bind(session, "SteamAPI_ISteamRemotePlay_GetSessionID") &&
              bind(together, "SteamAPI_ISteamRemotePlay_BSessionRemotePlayTogether") &&
              bind(begin, "SteamAPI_ISteamRemotePlay_BEnableRemotePlayTogetherDirectInput") &&
              bind(finish, "SteamAPI_ISteamRemotePlay_DisableRemotePlayTogetherDirectInput") &&
              bind(input, "SteamAPI_ISteamRemotePlay_GetInput"))) return false;
        initialized = init(nullptr) == 0;
        if (!initialized) return false;
        dispatch();
        pipe = getPipe();
        remote = getRemote();
        return pipe && remote;
    }
    bool enable() override { return begin(remote); }
    void disable() override { finish(remote); }
    void poll(Receiver &board) override {
        frame(pipe);
        Callback callback{};
        while (next(pipe, &callback)) {
            const auto id = callback.id;
            if (id == 331 && callback.bytes > 0 && callback.data) // GameOverlayActivated
                board.setOverlay(callback.data[0]);
            release(pipe);
            if (id == 704 || id == 103) { // SteamShutdown / SteamServersDisconnected
                board.stop("Steam unavailable");
                QCoreApplication::quit();
                return;
            }
            if (id == 5701 || id == 5702) { // Remote Play session connected / disconnected
                board.stop("Guests changed");
                nextScan = 0;
            }
        }
        if (board.now >= nextScan) {
            QList<quint32> ids;
            const auto size = count(remote);
            for (quint32 i = 0; i < size; ++i) {
                const auto id = session(remote, i);
                if (id && together(remote, id)) ids.append(id);
            }
            board.setSessions(ids);
            nextScan = board.now + 250;
        }
        if (!board.direct) return;
        std::array<Input, 128> events;
        for (int batch = 0; batch < 4; ++batch) {
            const auto size = input(remote, events.data(), events.size());
            if (size > events.size()) break;
            for (quint32 i = 0; i < size; ++i) board.receive(events[i]);
            if (size < events.size()) return;
        }
        board.stop("Input backlog");
    }
};
}

std::unique_ptr<Source> live(const QString &path) {
    if (qEnvironmentVariableIntValue("SteamAppId") <= 0) {
        qWarning("Launch this build through your own Steamworks test app.");
        return {};
    }
    auto source = std::make_unique<Steam>();
    if (!source->open(path)) {
        qWarning("Could not initialize Steamworks. Check the absolute SDK library path and v004 support.");
        return {};
    }
    return source;
}
}
