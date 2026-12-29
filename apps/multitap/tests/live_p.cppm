// Test-only endpoints. The real worker, helper, launch selection, controller
// identities, polling and permission socket run unchanged between them.
module;
#include <QFile>
#include <QProcess>
#include <array>
#include <csignal>
#include <span>
module multitap.steam:live_p;
import :first_p;
import multitap.livepad;
import multitap.gamepad;
import multitap.nativeinput;

namespace multitap::live
{
bool writable() { return true; }

void event(const char *name)
{
    QFile file("trial-events");
    if (!file.open(QIODevice::Append) || file.write(name) <= 0) qFatal("Cannot record startup event");
}

// Disconnected failure cases use a disposable process. The optional
// Proton integration suite still exercises the regular observer.
struct Trial : FirstPad {
    const QByteArray scenario = qgetenv("MULTITAP_TEST_STARTUP");
    QProcess child;
    bool simulated = false;

    static bool available() { return qEnvironmentVariableIsSet("MULTITAP_TEST_STARTUP") || FirstPad::available(); }
    bool start(const auto &game, const auto &reader, bool &pending)
    {
        if (scenario.isEmpty()) return FirstPad::start(game, reader, pending);
        if (scenario == "rejected") return false;
        recoverOnLaunch(child, pending);
        if (scenario == "missing") {
            child.start("./absent-observer");
            if (child.waitForStarted(1000)) qFatal("Unexpected observer");
            return false;
        }
        child.start("/bin/sleep", {"10"});
        if (!child.waitForStarted(1000)) return false;
        simulated = true;
        event("launched\n");
        if (scenario == "term") std::raise(SIGTERM);
        return scenario != "handshake";
    }
    bool alive() { return simulated ? scenario != "exited" : FirstPad::alive(); }
    bool ready() { return simulated ? scenario == "ready" : FirstPad::ready(); }
    bool send(Handle id, unsigned overrides, const pad::State &state, pad::Report &report)
    {
        return simulated || FirstPad::send(id, overrides, state, report);
    }
    ~Trial()
    {
        if (!simulated) return;
        // A short grace period in the parent used to kill the worker here.
        child.waitForFinished(200);
        child.terminate();
        if (!child.waitForFinished(500)) qFatal("Test child still running");
        event("cleaned\n");
    }
};

struct Game {
    Game(unsigned, bool) {}
    bool canStartTrial() const { return true; }
    bool resumeFailedStart() const { event("recovery\n"); return true; }
    bool open() const { return QFile::exists("window"); }
    QString steamRoot() const { return "."; }
    unsigned processId() const
    {
        QFile file("window");
        if (!file.open(QIODevice::ReadOnly)) return 0;
        return file.read(16).toUInt();
    }
    bool valid() const { return true; }
    bool running() const { return open(); }
    bool focused() const { return !QFile::exists("background"); }
};

struct Output {
    Controls previous;
    bool create() { return QFile("virtual").open(QIODevice::WriteOnly); }
    bool send(const Controls &next)
    {
        if (next == previous) return true;
        previous = next;
        QFile file("events");
        return file.open(QIODevice::Append) &&
               file.write(QByteArray::number(next.key[0] + 2 * next.key[1]) + '\n') > 0;
    }
    ~Output() { QFile::remove("virtual"); }
};

struct Reader {
    unsigned app;
    bool checking;
    Reader(unsigned id, pad::Worker mode) : app(id), checking(mode == pad::Worker::Check) {}
    Inventory inventory;
    bool refreshed = false;
    bool reconnect() { refreshed = true; return open(); }
    bool open()
    {
        QFile marker("reader-open");
        return qgetenv("SteamAppId") == QByteArray::number(app) && marker.open(QIODevice::Append) && marker.write("1") == 1;
    }
    auto manifest() const { return std::array<Handle, 13>{1,2,3,4,5,6,7,8,9,10,11,1,2}; }
    bool actions()
    {
        if (checking) qFatal("A check must never request fixed action names");
        return true;
    }
    int describe(Handle id, native::Context &context, bool permitted) const
    {
        if (permitted && !QFile::exists("no-actions")) context.set = 900;
        if (id == 11) return pad::Device::Unassigned;
        return id == 22 ? 1 : pad::Device::Unverified;
    }
    bool list(std::span<const Controller> &pads, bool refresh, native::Events *events = nullptr)
    {
        if (QFile::exists("existing")) {
            if (checking) {
                if (!events) qFatal("Missing action monitor");
                if (QFile::exists("host-tap"))
                    events->observe({11, 0, 0xfedcba9876543210ULL, {.digital = {1, 1}}});
                if (QFile::exists("guest-tap"))
                    events->observe({22, 1, 0xfedcba9876543210ULL, {.analog = {6, 0, -.9f, 1}}});
            }
            std::array<Handle, 3> handles{11, 22, 33};
            if (!inventory.update(handles, refresh, [](Handle id) {
                return Controller{id, id == 22 ? 93u : 0u};
            })) return false;
            pads = inventory.devices();
            return true;
        }
        std::array<Handle, 3> handles{4, 1, 2};
        if (QFile::exists("swapped")) handles = {1, 4, 2};
        if (QFile::exists("wrong-output")) handles[0] = 5;
        const bool gap = QFile::exists("empty-order") || (QFile::exists("stale") && !refreshed);
        const auto n = gap || !QFile::exists("virtual") ? 0 : !QFile::exists("sources") ? 1 :
                       QFile::exists("host-only") ? 2 : 3;
        if (!inventory.update(std::span(handles).first(n), refresh, [](Handle id) {
            return Controller{id, id == 2 && !QFile::exists("unmapped") ? 93u : 0u,
                              id == 4 || id == 5, true, id == 1 ? 5u : 2u};
        })) return false;
        pads = inventory.devices();
        return true;
    }
    pad::State read(Handle id)
    {
        if (checking) qFatal("A check must only consume action events");
        if (id == 11) return {QFile::exists("reader-up") ? 0u : 16u, {{.5f, 0}, {}}};
        if (id == 22) return {QFile::exists("guest-up") ? 32u : 48u, {{}, {0, -1}}};
        if (id == 33) return {.pressed = 64};
        if (id == 4) qFatal("Virtual pad reentered the mix");
        return {.pressed = id == 1 ? 16u : 32u};
    }
};
}
