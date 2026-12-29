module;
#include <QCoreApplication>
#include <QProcess>
#include <QList>
#include <QFile>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QUuid>
#include <array>
#include <bit>
#include <span>
#include <unistd.h>

module multitap.steam:pads_p;
import :roster_p;
#ifdef MULTITAP_LIVE_PAD
import :live_p;
#endif
import multitap.gamepad;
import multitap.setup;

namespace multitap
{
struct Controllers {
    unsigned endpoint = 0, currentApp = 0;
    unsigned primary = 0, driver = 0;
    QString instance;
    bool selected = false, liveReady = false;
    pad::Host bridge, direct;
    QProcess worker;
    using Worker = pad::Worker;
    Worker mode = Worker::None;
    bool startingGame = false;
    QString liveIssue, launcherIssue;
    QElapsedTimer heartbeat, waitingForAdapter;
    pad::Mixer mixer;
    QJsonObject state;
    bool enabled = false;
    QElapsedTimer checked, test;
    QString build;
    bool prepared = false;
    pad::Report lastOrder;
    unsigned seen = 0, sampled = 0, peak = 0, solo = 0, withHost = 0, allowedBefore = 0;
    unsigned testId = 0, returnedBy = 0;
    bool complete = false, readDuringTest = false;

    void selectGame(unsigned app, unsigned adapterEndpoint)
    {
        currentApp = app;
        endpoint = adapterEndpoint;
    }

    void takeBack() { primary = driver = 0; }
    bool handoff(unsigned slot, unsigned generation, unsigned destination, const QString &expected)
    {
        if ((slot || driver) && (expected.isEmpty() || expected != instance)) return false;
        if (!slot) {
            takeBack();
            return true;
        }
        if (selected || !bridge.detected ||
            slot < 2 || slot > lastOrder.controllers || !generation) return false;
        const auto rows = state.value("order").toArray();
        if (!destination || destination != lastOrder.devices[0].generation ||
            !rows.at(0).toObject().value("permitted").toBool() ||
            !rows.at(slot - 1).toObject().value("permitted").toBool() ||
            generation != lastOrder.devices[slot - 1].generation) return false;
        primary = lastOrder.devices[0].generation;
        driver = generation;
        return true;
    }
    void share()
    {
        takeBack();
        waitingForAdapter.invalidate();
        selected = enabled = true;
    }
    void awaitAdapter()
    {
        selected = true;
        waitingForAdapter.start();
    }

    static bool canCreatePad()
    {
#ifdef MULTITAP_LIVE_PAD
        return multitap::live::writable();
#else
        return false;
#endif
    }
    ~Controllers() { stopSharing(); }

    void forgetTest()
    {
        seen = sampled = peak = solo = withHost = returnedBy = 0;
        complete = readDuringTest = false;
    }

    void setTesting(bool on)
    {
        forgetTest();
        if (on) {
            if (!++testId) ++testId;
            test.start();
        } else {
            test.invalidate();
            if (mode == Worker::Check) stopWorker();
        }
    }

    int remaining()
    {
        if (!test.isValid()) return 0;
        const int seconds = 15 - int(test.elapsed() / 1000);
        if (seconds > 0) return seconds;
        test.invalidate();
        complete = true;
        return 0;
    }

    QString launchIssue(unsigned app)
    {
        prepared = false;
        build.clear();
        const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (runtime.isEmpty()) return {};
        QFile marker(runtime + "/multitap-pad-" + QString::number(app));
        if (!marker.open(QIODevice::ReadOnly)) return {};
        const auto fields = marker.read(128).split(' ');
        if (fields.size() < 3 || fields.size() > 4 || fields[0].toInt() <= 0) return {};
        // A previous launch, even one with a recycled PID, cannot light
        // the indicator for a game started without the launch option.
        QFile stat("/proc/" + QString::number(fields[0].toInt()) + "/stat");
        if (!stat.open(QIODevice::ReadOnly)) return {};
        const auto row = stat.read(1024);
        const auto start = row.lastIndexOf(") ");
        if (start < 0 || row.mid(start + 2).split(' ').value(19) != fields[1]) return {};
        if (fields.size() == 4) {
            const auto &label = fields[3];
            bool numeric = false;
            label.toDouble(&numeric);
            if (label == "GE") build = "GE-Proton";
            else if (label == "CachyOS") build = "Proton-CachyOS";
            else if (label == "Experimental" || label == "Hotfix" || (numeric && label.size() <= 5))
                build = "Proton " + QString::fromLatin1(label);
        }
        prepared = fields[2] == "Ready";
        return setup::problem(QString::fromLatin1(fields[2]));
    }

    QString startLive(Worker requested, bool onLaunch = false)
    {
        if (mode == requested) return {};
        if (mode == Worker::Check) setTesting(false);
        if (mode != Worker::None) return "Stop sharing before changing controller mode.";
        const auto issue = launchIssue(currentApp);
        if (!issue.isEmpty() && requested != Worker::Check) return issue;
        if (bridge.detected || prepared) {
            if (!onLaunch) return "The game started with a launch option. Check controller setup.";
            share();
            return {};
        }
#ifndef MULTITAP_LIVE_PAD
        return "This build has no live controller support.";
#else
        if (requested == Worker::First && !multitap::live::Trial::available()) return "Controller attachment needs GDB with Python.";
        if (requested == Worker::Virtual && !multitap::live::writable()) return "Cannot create a virtual pad. Check /dev/uinput access.";
        const auto fd = direct.openPair();
        if (fd < 0) return "Could not connect the live controller.";
        worker.setStandardOutputFile(QProcess::nullDevice());
        worker.setStandardErrorFile(QProcess::nullDevice());
        worker.setChildProcessModifier([fd] {
            if (dup2(fd, STDIN_FILENO) < 0) _exit(2);
        });
        const auto command = requested == Worker::Check ? "--check-pads" :
                             requested == Worker::First ? "--first-pad" : "--live-pad";
        worker.start(QCoreApplication::applicationFilePath(), {command, QString::number(currentApp)}, QIODevice::ReadOnly);
        const bool started = worker.waitForStarted(750);
        close(fd);
        worker.setChildProcessModifier({});
        if (!started) {
            if (worker.state() != QProcess::NotRunning) worker.kill();
            direct.reset();
            return "Could not start the live controller.";
        }
        liveIssue.clear();
        setTesting(false);
        lastOrder = {};
        heartbeat.start();
        startingGame = onLaunch;
        mode = requested;
        if (mode != Worker::Check) share();
        return {};
#endif
    }

    void stopWorker()
    {
        if (mode == Worker::None) return;
        // A trial may still be waiting for child startup (500 ms) and
        // needs up to two 300 ms waits to unwind before the final check.
        const int grace = mode == Worker::First ? 1500 : 100;
        direct.reset();
        mode = Worker::None;
        liveReady = false;
        if (worker.state() != QProcess::NotRunning && !worker.waitForFinished(grace)) {
            worker.kill();
            worker.waitForFinished(100);
        }
    }

    void stopSharing()
    {
        takeBack();
        waitingForAdapter.invalidate();
        selected = false;
        startingGame = false;
        liveIssue.clear();
        setTesting(false);
        stopWorker();
        if (!bridge.detected) lastOrder = {};
        enabled = false;
        mixer = {};
    }

    void clear()
    {
        stopSharing();
        instance = QUuid::createUuid().toString(QUuid::Id128);
        lastOrder = {};
        prepared = false;
        build.clear();
        bridge.reset();
        state = {};
        launcherIssue.clear();
        checked.invalidate();
    }

    static bool permitted(const Seat &s)
    {
        return s.stream && (s.inputs.observed & 1) && (s.inputs.requested & 1) &&
               !((s.inputs.awaiting | s.inputs.unknown) & 1);
    }

    static bool simulate(Seat &s, const QJsonObject &request)
    {
        if (!permitted(s)) return false;
        const auto control = request.value("control").toString();
        for (unsigned i = 0; i < pad::buttons.size(); ++i) {
            if (control != pad::buttons[i]) continue;
            if (request.value("enabled").toBool()) s.demoPad.pressed |= 1u << i;
            else s.demoPad.pressed &= ~(1u << i);
            return true;
        }
        for (unsigned i = 0; i < pad::sticks.size(); ++i) {
            if (control != pad::sticks[i]) continue;
            s.demoPad.axes[i] = {float(request.value("x").toDouble()), float(request.value("y").toDouble())};
            return true;
        }
        return false;
    }

    QJsonArray order(const QList<Seat> &seats, bool available, bool testing, bool adapter)
    {
        std::array<int, pad::limit> players{};
        unsigned permittedSlots = 0, measured = 0, pulses = 0, alone = 0, together = 0, changed = 0;
        const bool fresh = testing && available && lastOrder.sampled == testId;
        for (unsigned i = 0; i < lastOrder.controllers; ++i) {
            const auto &device = lastOrder.devices[i];
            const bool local = device.known && !device.session;
            bool allowed = local;
            if (device.known && !local) {
                int slot = 0;
                for (const auto &s : seats) {
                    if (s.link()) continue;
                    ++slot;
                    if (s.stream != device.session) continue;
                    players[i] = slot;
                    allowed = permitted(s);
                    break;
                }
            }
            const bool pulse = fresh && allowed && device.active;
            if (allowed) permittedSlots |= 1u << i;
            const bool perDevice = adapter || device.gamepadSlot != pad::Device::NotChecked;
            if (allowed && (!perDevice || (device.nativeSample & pad::Device::Sampled)))
                measured |= 1u << i;
            if (adapter && enabled && i && device.contributing && (device.nativeSample & pad::Device::Returned))
                changed |= 1u << i;
            if (pulse) {
                pulses |= 1u << i;
                if (device.active & pad::Device::Solo) alone |= 1u << i;
                if (!local && (device.active & pad::Device::WithHost)) together |= 1u << i;
            }
        }
        if (allowedBefore != permittedSlots) forgetTest();
        allowedBefore = permittedSlots;
        if (fresh) {
            if (mode == Worker::First && lastOrder.route == pad::Route::AppliedInTest) readDuringTest = true;
            if (permittedSlots & 1) returnedBy |= changed & measured & pulses;
            sampled |= measured;
            seen |= pulses;
            solo |= alone;
            withHost |= together;
            if (lastOrder.peak > peak) peak = lastOrder.peak;
        }
        QJsonArray rows;
        for (unsigned i = 0; i < lastOrder.controllers; ++i) {
            const auto &device = lastOrder.devices[i];
            const bool allowed = permittedSlots & (1u << i);
            // This ordinal is the position in the native controller list.
            // Only a verified round trip can identify a Steam gamepad slot.
            const auto slot = i + 1 + (lastOrder.outputSlot && i + 1 >= lastOrder.outputSlot);
            QJsonObject row{{"slot", int(slot)}, {"player", players[i]}, {"local", bool(device.known && !device.session)},
                            {"known", bool(device.known)}, {"permitted", allowed},
                            {"active", bool(pulses & (1u << i))}, {"seen", bool(seen & (1u << i))},
                            {"contributing", available && enabled && allowed && bool(device.contributing)}};
            if (bridge.detected && !selected) row.insert("generation", int(device.generation));
            if (device.gamepadSlot != pad::Device::NotChecked)
                row.insert("gamepadSlot", device.gamepadSlot);
            if (adapter || device.gamepadSlot != pad::Device::NotChecked)
                row.insert("sampled", bool(sampled & (1u << i)));
            if (testing || complete) {
                if (adapter && enabled && i) row.insert("returned", bool(returnedBy & (1u << i)));
                row.insert("solo", bool(solo & (1u << i)));
                if (!row.value("local").toBool()) row.insert("withHost", bool(withHost & (1u << i)));
            }
            if (device.inputType == 2) row.insert("model", "Xbox 360");
            if (device.inputType == 5) row.insert("model", "PS4");
            rows.append(row);
        }
        return rows;
    }

    void remember(const pad::Report &report)
    {
        if (lastOrder.controllers != report.controllers || lastOrder.outputSlot != report.outputSlot) forgetTest();
        for (unsigned i = 0; i < lastOrder.controllers; ++i) {
            const auto &now = report.devices[i];
            const auto &old = lastOrder.devices[i];
            if (i >= report.controllers || now.known != old.known ||
                now.session != old.session || now.generation != old.generation ||
                now.gamepadSlot != old.gamepadSlot)
                forgetTest();
        }
        lastOrder = report;
    }

    bool update(bool demo, unsigned app, QList<Seat> &seats)
    {
        if (!demo && !app) return false;
        pad::Policy policy{};
        policy.enabled = enabled;
        const auto seconds = remaining();
        if (!seconds && mode == Worker::Check) stopWorker();
        policy.testing = seconds > 0 ? testId : 0;
        pad::Report simulated;
        std::array<pad::Source, pad::limit> eligible{};
        unsigned count = 0;
        for (auto &s : seats) {
            if (demo && s.stream && simulated.controllers < pad::limit) {
                auto &device = simulated.devices[simulated.controllers++];
                device.session = s.stream;
                device.known = 1;
                device.contributing = enabled && permitted(s);
                if (policy.testing && permitted(s)) simulated.sampled = policy.testing;
                if (policy.testing && permitted(s) && s.demoPad.active())
                    device.active = pad::Device::Input;
            }
            if (!permitted(s)) {
                if (demo) s.demoPad = {};
                continue;
            }
            if (count == pad::limit) break;
            if (demo) eligible[count] = {s.stream, s.demoPad};
            policy.sessions[count++] = s.stream;
        }
        if (driver) {
            const auto allowed = [&](const pad::Device &device) {
                return policy.permits(device.known, device.session);
            };
            bool found = false;
            for (unsigned i = 1; i < lastOrder.controllers; ++i)
                if (lastOrder.devices[i].generation == driver && allowed(lastOrder.devices[i])) found = true;
            if (!found || !allowed(lastOrder.devices[0]) || lastOrder.devices[0].generation != primary) takeBack();
            policy.primary = primary;
            policy.driver = driver;
        }
        QString issue;
        if (!demo && !bridge.detected) {
            if (!checked.isValid() || checked.hasExpired(1000)) {
                launcherIssue = launchIssue(app);
                checked.start();
            }
            issue = launcherIssue;
        }
        bool available = demo || (issue.isEmpty() && bridge.publish(endpoint, mode != Worker::None ? pad::Policy{} : policy));
        if (waitingForAdapter.isValid()) {
            if (!issue.isEmpty()) waitingForAdapter.invalidate();
            else if (bridge.detected || prepared) share();
            else if (waitingForAdapter.hasExpired(90000)) {
                waitingForAdapter.invalidate();
                liveIssue = "No launch adapter detected. Check the game’s launch option.";
            }
        }
        if (mode != Worker::None) {
            // A configured game might only start polling after the window
            // regains focus. Never let both routes produce input.
            const bool conflict = bridge.detected || prepared || (!launcherIssue.isEmpty() && mode != Worker::Check);
            available = !conflict && direct.publish(0, policy);
            if (available) {
                heartbeat.restart();
                if (direct.report.ready) liveReady = true;
            }
            if (available && direct.report.route != pad::Route::Starting &&
                direct.report.route != pad::Route::AwaitFocus) startingGame = false;
            if (conflict || worker.state() == QProcess::NotRunning || heartbeat.hasExpired(1500)) {
                const int code = worker.state() == QProcess::NotRunning && worker.exitStatus() == QProcess::NormalExit
                                     ? worker.exitCode() : -1;
                const bool checking = mode == Worker::Check;
                const bool takeAdapter = startingGame && (bridge.detected || prepared) && launcherIssue.isEmpty();
                const bool keepChoice = selected && liveReady;
                stopSharing();
                selected = keepChoice;
                available = false;
                if (conflict) {
                    if (takeAdapter) share();
                    if (!checking && !enabled && launcherIssue.isEmpty()) liveIssue = "Launch adapter detected. Use Shared instead.";
                } else if (code == 3) liveIssue = "Couldn’t find the running game’s XWayland window.";
                else if (code == 4) liveIssue = "Steam Input actions aren’t available for this game.";
                else if (code == 5) liveIssue = "Controller identity changed. Check Steam’s controller list.";
                else if (code == 6) liveIssue = "Couldn’t create or update a gamepad. Check /dev/uinput access.";
                else if (code == 7) liveIssue = "The first controller trial couldn’t start. Use the launch option.";
                else if (code == 8) liveIssue = "The first controller trial stopped during play. Use the launch option.";
                else if (code == 9) liveIssue = "Controller setup failed after startup. Use the launch option.";
                else if (code == 10) liveIssue = "The controller helper exited before it was ready. Use the launch option.";
                else if (code == 11) liveIssue = "Controller startup timed out. Use the launch option.";
                else if (checking) liveIssue = "The controller check stopped. Focus the game and retry.";
                else if (code) liveIssue = "The live controller stopped. Retry sharing.";
            }
        }
        const bool checking = mode == Worker::Check;
        const bool attached = mode == Worker::First;
        const bool live = mode == Worker::Virtual || attached;
        if (!liveIssue.isEmpty() && !bridge.detected) issue = liveIssue;
        if (demo) {
            unsigned active = 0;
            for (unsigned i = 0; i < simulated.controllers; ++i)
                if (simulated.devices[i].active) active |= 1u << i;
            pad::Activity activity;
            activity.observe(active, simulated);
            activity.write(simulated);
            simulated.contributors = count;
            simulated.ready = 1;
            remember(simulated);
        } else if (available) {
            // Preserve completed checks across focus changes. A change in
            // controller identities or permissions invalidates the result.
            remember(mode != Worker::None ? direct.report : bridge.report);
        } else if (!live && !checking && !bridge.detected && !complete) lastOrder = {};

        const unsigned members = enabled && available ? lastOrder.contributors : 0;
        const bool applied = attached && members > 1 &&
            (lastOrder.route == pad::Route::Applied || lastOrder.route == pad::Route::AppliedInTest);
        const bool adapter = !demo && bridge.detected && mode == Worker::None;
        const auto rows = order(seats, available, test.isValid(), adapter);
        QJsonObject next{{"detected", demo || live || bridge.detected}, {"available", available}, {"enabled", enabled}, {"selected", selected},
                         {"controllers", available ? int(lastOrder.controllers) : 0}, {"order", rows},
                         {"permitted", int(count)}, {"contributors", int(members)}, {"active", members > 1 && (demo || (live ? !attached || applied : bool(lastOrder.returned)))},
                         {"testing", test.isValid()}, {"remaining", test.isValid() ? seconds : 0},
                         {"ready", available && bool(lastOrder.ready)}};
        if (bridge.detected && !selected && !demo) {
            next.insert("instance", instance);
            next.insert("canHandoff", lastOrder.controllers > 1);
            if (driver) {
                next.insert("handoff", int(driver));
                next.insert("driving", available && lastOrder.returned ? int(lastOrder.driver) : 0);
            }
        }
        if (test.isValid() || complete) {
            QJsonObject result{{"complete", complete}, {"sampled", std::popcount(sampled)},
                               {"detected", std::popcount(seen)}, {"peak", int(peak)}};
            if (attached) result.insert("applied", readDuringTest);
            if (adapter && enabled) result.insert("applied", returnedBy != 0);
            next.insert("check", result);
        }
#ifdef MULTITAP_LIVE_PAD
        if (!demo && !selected && !live && !prepared && !bridge.detected) {
            next.insert("canCheck", true);
            if (launcherIssue.isEmpty() && multitap::live::writable()) next.insert("canLive", true);
        }
        if (checking) {
            next.insert("monitor", !available || (lastOrder.route == pad::Route::Starting && !lastOrder.controllers) ? "starting" :
                                   lastOrder.route == pad::Route::Starting ? "layout" :
                                   lastOrder.ready ? "ready" : "focus");
        }
#endif
        if (live) {
            const auto phase = available ? direct.report.route : pad::Route::Starting;
            if (lastOrder.outputSlot) next.insert("outputSlot", int(lastOrder.outputSlot));
            const bool focus = phase == pad::Route::Focus || phase == pad::Route::AwaitFocus;
            next.insert("live", phase == pad::Route::Recovering ? "recovering" :
                                phase == pad::Route::Reorder ? "reorder" : focus ? "focus" :
                                phase == pad::Route::Ready || applied ? "ready" : "starting");
            if (attached) {
                next.insert("firstPad", true);
                next.insert("applied", applied);
            } else if ((phase == pad::Route::Ready || phase == pad::Route::Focus) && !lastOrder.controllers)
                next.insert("connectPads", true);
        }
        if (waitingForAdapter.isValid()) next.insert("awaitingAdapter", true);
        if (prepared && !bridge.detected) next.insert("waiting", true);
        if (!build.isEmpty()) next.insert("build", build);
        if (!issue.isEmpty()) next.insert("issue", issue);
        if (demo) {
            const auto output = enabled ? mixer.combine({eligible.data(), count}) : eligible.front().state;
            QJsonArray pressed;
            for (unsigned i = 0; i < pad::buttons.size(); ++i)
                if ((output.pressed >> i) & 1) pressed.append(pad::buttons[i]);
            next.insert("buttons", pressed);
            for (unsigned i = 0; i < pad::sticks.size(); ++i)
                next.insert(pad::sticks[i], QJsonArray{output.axes[i].x, output.axes[i].y});
        }
        if (state == next) return false;
        state = next;
        return true;
    }
};
}
