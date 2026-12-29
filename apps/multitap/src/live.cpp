module;
#include <QByteArray>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <csignal>
#include <span>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

module multitap.steam;
import :live_p;
import multitap.gamepad;
import multitap.livepad;
import multitap.nativeinput;

namespace multitap
{
int runLivePad(pad::Worker mode, unsigned app)
{
    using namespace live;
    const bool attach = mode == pad::Worker::First;
    const bool checking = mode == pad::Worker::Check;
    const auto requested = [checking](const pad::Policy &policy) {
        return checking ? !policy.enabled && policy.testing : bool(policy.enabled);
    };
    ucred peer{};
    socklen_t size = sizeof(peer);
    // Parent loss closes the permission channel. Unwind the trial normally
    // so that shutdown also runs the startup recovery guard.
    static volatile std::sig_atomic_t stopping = 0;
    if (attach) {
        struct sigaction action{};
        action.sa_handler = [](int) { stopping = 1; };
        sigemptyset(&action.sa_mask);
        if (sigaction(SIGTERM, &action, nullptr)) return 2;
    }
    if (prctl(PR_SET_PDEATHSIG, SIGTERM) ||
        getsockopt(STDIN_FILENO, SOL_SOCKET, SO_PEERCRED, &peer, &size) ||
        peer.uid != getuid() || peer.pid != getppid()) return 2;
    pad::Client channel(STDIN_FILENO);
    if (attach && app != pad::trialApp) return 7;
    Game game(app, attach);
    // Steam announces a game before Proton has created its window. Keep
    // acknowledging the helper while we wait. No input device exists yet.
    QElapsedTimer elapsed;
    elapsed.start();
    while (!game.open()) {
        if (stopping) return 0;
        if (!game.valid() || elapsed.hasExpired(90000)) return 3;
        const auto policy = channel.poll(0);
        if (!policy.sent && elapsed.hasExpired(750)) return 0;
        if (policy.sent && !requested(policy)) return 0;
        if (channel.pending()) channel.respond({.route = pad::Route::Starting});
        usleep(80000);
    }
    if (!qputenv("SteamAppId", QByteArray::number(app))) return 4;
    Reader reader(app, mode);
    if (!reader.open()) return 4;
    if (checking) {
        // A timed Separate check owns only its reader. It cannot promote
        // itself to sharing or construct an output or trial observer.
        native::Check monitor;
        std::span<const Controller> devices;
        while (game.running()) {
            const auto policy = channel.poll(0);
            if (!policy.sent && elapsed.hasExpired(750)) break;
            if (policy.sent && !requested(policy)) break;
            if (policy.sent) {
                monitor.events.begin();
                if (!reader.list(devices, channel.pending(), &monitor.events)) return 5;
                monitor.frame(devices, policy, game.focused(), channel.pending(), channel.changed(),
                              [&](Handle id, native::Context &context, bool permitted) {
                                  return reader.describe(id, context, permitted);
                              });
                if (channel.pending()) {
                    channel.respond(monitor.report);
                    monitor.sent();
                }
            }
            usleep(monitor.report.ready ? 4000 : 20000);
        }
        return 0;
    }
    Router router(attach);
    // Destroy the observer before checking for an orphaned startup stop.
    bool startingTrial = false;
    const auto recover = qScopeGuard([&] {
        if (startingTrial) game.resumeFailedStart();
    });
    Trial first;
    Output output;
    elapsed.restart();
    bool created = false, connected = false, manifest = false, reading = true;
    QElapsedTimer missing;
    bool refreshed = false;
    std::span<const Controller> pads;
    while (!stopping && game.running()) {
        const auto policy = channel.poll(0);
        if (!policy.sent && (connected || elapsed.hasExpired(750))) break;
        if (!policy.sent) { usleep(5000); continue; }
        if (stopping || !policy.enabled) break;
        connected = true;
        const bool focus = game.focused();
        const bool listed = reading && reader.list(pads, channel.pending());
        if (listed && !manifest && channel.pending()) manifest = reader.actions();
        if (!attach && created && router.hasOutput() && (!listed || !manifest || !router.identify(pads))) {
            // A swap or overlay transition can temporarily hide all devices.
            // Release held controls, but keep the virtual device and policy
            // channel alive. Never replace the output or guess its new slot.
            if (!output.send(Controls{})) return 6;
            router.pauseOutput();
            if (channel.pending()) channel.respond(router.report);
            if (!missing.isValid()) missing.start();
            // Some Steam pipes remain empty after focus returns. Only
            // refresh our own reader, at most once per interruption.
            if (focus && !refreshed && missing.hasExpired(1500) && (!listed || pads.empty())) {
                reading = reader.reconnect();
                refreshed = reading;
                manifest = false;
                missing.restart();
            }
            usleep(50000);
            continue;
        }
        missing.invalidate();
        refreshed = false;
        if (!listed) return 5;
        if (attach) {
            if (!created && manifest) {
                if (stopping || !channel.current()) break;
                if (!game.canStartTrial()) return 7;
                if (!first.start(game, reader, startingTrial)) return startingTrial ? 9 : 7;
                created = true;
                elapsed.restart();
            }
            if (!created && elapsed.hasExpired(30000)) return 4;
            if (created && !first.alive()) return startingTrial ? 10 : 8;
            if (!created || !first.ready()) {
                if (created && elapsed.hasExpired(5000)) return 11;
                router.report.route = pad::Route::Starting;
            } else {
                startingTrial = false;
                const auto state = router.frame(pads, policy, focus, channel.changed(),
                                                [&](Handle id) { return reader.read(id); });
                if (stopping || !channel.current()) break;
                const auto handle = router.report.contributors > 1 ? pads[pad::destination].handle : 0;
                if (!first.send(handle, router.overrides, state, router.report)) return 8;
            }
        } else if (!created) {
            router.report.route = focus ? pad::Route::Starting : pad::Route::AwaitFocus;
            if (focus && manifest && elapsed.hasExpired(350)) {
                if (pads.size() >= pad::limit) return 5;
                router.beforeCreation(pads);
                if (!output.create()) return 6;
                created = true;
                elapsed.restart();
            } else if (focus && !manifest && elapsed.hasExpired(30000)) return 4;
        } else if (elapsed.hasExpired(350)) {
            // Let Steam enumerate concurrent hot plugs together before
            // choosing a unique new local pad. Never forward while settling.
            if (!router.hasOutput() && !router.identify(pads)) return 5;
            const auto state = router.frame(pads, policy, focus, channel.changed(),
                                            [&](Handle id) { return reader.read(id); });
            if (router.report.route == pad::Route::Starting && elapsed.hasExpired(15000)) return 5;
            if (!channel.current()) break;
            if (!output.send(Controls(state))) return 6;
        }
        if (channel.pending()) {
            channel.respond(router.report);
            router.sent();
        }
        usleep(focus && created ? 4000 : 20000);
    }
    return 0;
}
}
