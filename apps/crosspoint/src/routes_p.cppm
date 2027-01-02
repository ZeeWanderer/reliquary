module;
#include <QByteArray>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonObject>
#include <QMap>
#include <QPointer>
#include <QScopeGuard>
#include <QSet>
#include <QSocketNotifier>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>
#include <atomic>
#include <cerrno>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <unistd.h>
#include <utility>

module crosspoint.output:routes_p;
import crosspoint.hid;
import crosspoint.hidpp;
import :keycontrols_p;
import crosspoint.assignments;
import crosspoint.dispatch;
import crosspoint.livescript;
import crosspoint.scripts;
import crosspoint.keycontrols;
import crosspoint.mixer;
import crosspoint.profiles;
import crosspoint.shortcuts;
import crosspoint.textoutput;
import reliquary.jobs;

namespace crosspoint
{
struct FnSource {
    QString endpoint;
    std::shared_ptr<Hid> listener;
    int index = 0;
    fnRow::State state{};

    bool changed(const QByteArray &packet) const
    {
        return fnRow::changed(packet, listener->address(), index, state);
    }

    bool ready() const
    {
        // Before the grant, discard queued key masks but never lose an
        // inversion or receiver change behind a reply to the writer.
        return hidpp::clearPending(listener->descriptor(), listener->address(),
            [this](const QByteArray &packet) { return changed(packet); }) == hidpp::Readiness::Ready;
    }
};

// A second descriptor receives programmable-row and Fn notifications.
// Hid::request may discard unrelated reports on the writer descriptor.
class RowEvents final : public QObject
{
    FnSource source;
    QSocketNotifier ready;
public:
    RowEvents(const FnSource &fn, int feature, std::function<void(int)> send,
              std::function<void(bool disconnected)> lost)
        : source(fn), ready(source.listener->descriptor(), QSocketNotifier::Read)
    {
        connect(&ready, &QSocketNotifier::activated, this, [this, send, lost, feature] {
            const auto &channel = *source.listener;
            bool disconnected = false;
            for (;;) {
                char bytes[64];
                const auto count = ::read(channel.descriptor(), bytes, sizeof(bytes));
                if (count < 0 && errno == EINTR)
                    continue;
                if (count < 0 && errno == EAGAIN)
                    return;
                if (count <= 0) {
                    disconnected = !count || errno == ENODEV || errno == ENXIO || errno == EIO;
                    break;
                }
                const auto packet = QByteArray::fromRawData(bytes, count);
                if (source.changed(packet)) {
                    disconnected = true;
                    break;
                }
                const int mask = actions::report(packet, feature, channel.address());
                if (mask >= 0 && send)
                    send(mask);
                else if (mask != actions::IgnoreRow) {
                    disconnected = mask == actions::DisconnectedRow;
                    break;
                }
            }
            ready.setEnabled(false);
            QMetaObject::invokeMethod(this, [lost, disconnected] { lost(disconnected); }, Qt::QueuedConnection);
        });
    }
};

// Accessed on the serialized HID worker only. Never switch the keyboard
// into host profile mode, change its Fn setting or write onboard memory.
struct RowLease {
    enum class Link { Present, Missing, Replaced, FnOff, FnTimeout };
    static QString fnOffMessage() { return QStringLiteral("Fn inversion is off. Enable it in Fn row to use assignments."); }
    QString endpoint, selected, owner;
    actions::Diversion diversion;
    Link link = Link::Present;

    actions::RowControl control(Hid &hid) const
    {
        return {
            [&hid](int i, int f, const QByteArray &data) { return hid.request(i, f, data); },
            [this, &hid] {
                const auto current = keyboardEndpoint(owner, false, endpoint);
                return current.path == endpoint && current.route == selected && hid.attached();
            }
        };
    }

    void disconnect(const KeyboardTarget &current)
    {
        // Never write the previous feature index to a replacement. A
        // sleeping receiver can leave the old HID node in the filesystem.
        if (diversion.active() && (current.path != endpoint || current.route != selected))
            *this = {};
        else
            stop();
    }

    void stop()
    {
        if (!diversion.active() && !diversion.pending())
            return;
        if (QFileInfo::exists(endpoint)) {
            Hid hid(endpoint, Hid::Model::ProXTkl, selected);
            diversion.stop(control(hid));
        }
        diversion = {};
        endpoint.clear();
        selected.clear();
        owner.clear();
    }

    actions::Map sync(const QString &dir, const QString &profile, const ProfileSnapshot &inputs, const QString &unit,
                      bool ready, const std::atomic_bool &cancelled, scripts::Program &script, FnSource &fn)
    {
        link = Link::Present;
        if (profile.isEmpty()) {
            stop();
            return {};
        }
        const auto *index = &inputs.index();
        if (!keyboardGrants(*index, "assignments").contains(unit))
            throw QStringLiteral("Cannot confirm assignment access.");
        const auto layers = inputs.layers(unit);
        if (!layers)
            throw QStringLiteral("Could not load assignments.");
        const auto values = activeAssignments(dir, *index, profile, unit, layers->base, layers->active, false);
        if (!values)
            throw QStringLiteral("Missing keyboard macro. Repair or reset its assignment, then retry.");
        auto map = actions::compile(*values, false);
        if (!map)
            throw QStringLiteral("Unknown F-row assignment. Reset the affected slot.");
        if (!map->custom) {
            stop();
            return {};
        }
        script = scripts::program(dir, *index, profile, unit, map->scriptControls(false), false);
        const auto current = keyboardEndpoint(unit);
        const auto &path = current.path;
        const auto &route = current.route;
        if (path != endpoint || route != selected || diversion.pending())
            disconnect(current);
        if (path.isEmpty()) {
            link = Link::Missing;
            throw QStringLiteral("Waiting for the saved keyboard. Reconnect or retry.");
        }
        if (cancelled)
            return *map;
        Hid hid(path, Hid::Model::ProXTkl, route);
        // Open on the worker before GET. The same event queue follows
        // the result into either the idle watch or the active listener.
        fn.endpoint = path;
        fn.listener = std::make_shared<Hid>(path, Hid::Model::ProXTkl, route);
        const auto attached = [&] {
            return hid.attached() && fn.listener->attached() && fn.listener->address() == hid.address();
        };
        const auto verify = qScopeGuard([&] {
            if (!attached())
                link = Link::Replaced;
        });
        const auto state = fnRow::transfer([&](int i, int f, const QByteArray &data, int timeout) {
            if (i)
                fn.index = i;
            try {
                return hid.request(i, f, data, timeout);
            } catch (const QString &) {
                if (hid.timedOut())
                    link = Link::FnTimeout;
                throw;
            }
        }, [&] { return !cancelled && attached(); });
        fn.state = state;
        if (!state.inverted) {
            link = Link::FnOff;
            throw fnOffMessage();
        }
        if (!ready || cancelled)
            return *map;
        if (!diversion.active()) {
            const auto check = [&] {
                if (!attached() || !fn.ready()) {
                    link = Link::Replaced;
                    throw QStringLiteral("Keyboard or Fn state changed. Recheck the F row.");
                }
            };
            endpoint = path;
            selected = route;
            owner = unit;
            diversion.start(control(hid), [&] {
                check();
                return !cancelled;
            });
            if (diversion.active())
                check();
        }
        return *map;
    }
};

class ActionRoutes final : public QObject
{
    // A job owner's destruction immediately revokes permission to start
    // processes. The shared scheduler also drops the pending delivery.
    struct Pending : QObject {
        std::stop_source stop;
        ~Pending() override { stop.request_stop(); }
    };
    using Jobs = QMap<quint64, std::shared_ptr<Pending>>;
    struct Source {
        actions::Map map;
        actions::Held held;
        std::shared_ptr<RowEvents> events;
        QString endpoint;
        quint64 generation = 0;
        bool commandsPending = false;
        Jobs direct;
        scripts::Program program;
        quint64 ticket = 0;
        std::shared_ptr<scripts::Run> run;
    };
    QMap<QString, Source> sources;
    // A saved keyboard grant can outlive its listener. Only the physical
    // down mask survives interruption, never a selector or dispatched action.
    QMap<QString, actions::Held> interruptedRows;
    actions::ShiftHolders selectors;
    void setSelector(const QString &unit, bool down)
    {
        if (!selectors.set(unit, down)) return;
        if (shiftChanged)
            for (auto it = sources.cbegin(); it != sources.cend(); ++it)
                if (it.key() != unit && it->map.sharedShift && it->map.usesWheelInputs())
                    shiftChanged(it.key());
        if (selectors.units().isEmpty()) status.remove("shiftHolders");
        else status["shiftHolders"] = selectors.units().values();
        changed();
    }
    void clearSelectors()
    {
        selectors.clear();
        if (status.remove("shiftHolders")) changed();
    }
    QMap<QString, RowLease> leases;
    QMap<QString, std::shared_ptr<std::atomic_bool>> work;
    QSet<QString> paused, absent, suspended, waitingForFn;
    // With inversion off, watch only the device's state. No diversion,
    // virtual input, key dispatch or polling is needed.
    QMap<QString, std::shared_ptr<RowEvents>> fnWatches;
    void resetFnWaiters()
    {
        fnWatches.clear();
        for (const auto &id : std::exchange(waitingForFn, {})) {
            paused.remove(id);
            status.remove(id + "/actionError");
        }
    }
    // A cable handoff must not restart compositor discovery. Keep only
    // the virtual endpoints, never a source or its held actions.
    QSet<QString> reconnecting;
    quint64 nextTicket = 0;
    Jobs pending;
    actions::Dispatcher sink;
    const std::shared_ptr<QString> scriptSlot = std::make_shared<QString>();
    QTimer settle;
    QElapsedTimer clock;
    QTimer playback;
    bool started = false;
    QThreadPool &pool;
    const QString &directory, &active;
    const ProfileSnapshot &settings;
    const bool &unlocked;
    QVariantMap &status;
    const std::function<void()> &changed;
    quint64 serial = 0;
    AudioCycle audio;
    QString textOwner;
    TextOutput text{[this](const QString &error) {
        if (textOwner.isEmpty())
            return;
        if (!error.isEmpty()) {
            status[textOwner + "/textError"] = error;
            stopText();
        } else {
            status["textReady"] = true;
            status.remove(textOwner + "/textError");
            sink.setTextOutput([this](const QString &value) { return text.send(value); });
        }
        changed();
    }};

    void stopText()
    {
        if (textOwner.isEmpty())
            return;
        textOwner.clear();
        status.remove("textOwner");
        status.remove("textReady");
        text.stop();
        if (!sink.setTextOutput({}))
            failedOutput();
        else
            schedule();
    }

    void schedule()
    {
        const auto due = sink.deadline();
        if (due < 0)
            playback.stop();
        else
            playback.start(int(qMax<qint64>(0, due - clock.elapsed())));
        bool notify = false;
        for (auto it = sources.cbegin(); it != sources.cend(); ++it) {
            const auto key = it.key() + "/playing";
            const auto playing = sink.playing(it.key()) || status.contains(it.key() + "/scriptMacro");
            if (playing == status.contains(key))
                continue;
            if (playing)
                status.insert(key, true);
            else
                status.remove(key);
            notify = true;
        }
        if (notify)
            changed();
    }
    void cancel(const QString &id)
    {
        if (auto task = work.take(id))
            *task = true;
    }
    void commandResult(const QString &field, const QString &error)
    {
        if (status.value(field).toString() == error)
            return;
        if (error.isEmpty())
            status.remove(field);
        else
            status.insert(field, error);
        changed();
    }
    bool ownsRoute(const QString &id) const
    {
        const auto source = sources.constFind(id);
        return unlocked && started && !paused.contains(id) &&
               source != sources.cend() && source->generation &&
               (source->events ? grants.contains(id) : status.value(id + "/software").toBool());
    }
    bool canLaunch(const QString &id) const
    {
        return !settle.isActive() && ownsRoute(id) && !sources.constFind(id)->commandsPending;
    }
    void launch(Pending *owner, const QStringList &requests, const QJsonObject &checked,
                const std::function<void(const QString &)> &done)
    {
        namespace jobs = reliquary::jobs;
        // A macro submits one step, direct controls submit one ordered
        // report. Never coalesce separate presses of the same shortcut.
        if (!jobs::submit(owner, "crosspoint.shortcuts.launch", jobs::Lane::Io, jobs::Priority::Control,
            [root = directory, requests, checked, stop = owner->stop.get_token(), done](std::stop_token) {
                const auto issue = shortcuts::launch(root, requests, checked, stop);
                return [done, issue] { done(issue); };
            }, {.resource = "crosspoint.shortcuts.launch"}))
            done("The launcher is busy. Try again.");
    }
    actions::Dispatcher::Launch launchAction(const QString &id, quint64 generation, const QJsonObject &checked)
    {
        return [this, id, generation, checked](const QString &shortcut, quint64 ticket, qint64) {
            if (!canLaunch(id) || sources.constFind(id)->generation != generation)
                return false;
            auto &owner = pending[ticket];
            owner = std::make_shared<Pending>();
            launch(owner.get(), {shortcut}, checked, [this, id, generation, ticket](const QString &issue) {
                pending.remove(ticket);
                if (!sink.awaitingLaunch(ticket))
                    return;
                const bool valid = canLaunch(id) && sources.constFind(id)->generation == generation;
                sink.finishLaunch(ticket, valid && issue.isEmpty(), clock.elapsed());
                if (valid)
                    commandResult(id + "/shortcutError", issue);
                schedule();
            });
            return true;
        };
    }
    void prepare(const QString &id, const QStringList &targets, quint64 check)
    {
        const auto reject = [&](const QString &reason = {}) {
            sink.finishCheck(check, {}, clock.elapsed());
            if (!reason.isEmpty())
                commandResult(id + "/shortcutError", reason);
        };
        if (!canLaunch(id))
            return reject();
        const auto generation = sources.constFind(id)->generation;
        auto &owner = pending[check];
        owner = std::make_shared<Pending>();
        namespace jobs = reliquary::jobs;
        if (!jobs::submit(owner.get(), "crosspoint.macro.check", jobs::Lane::Io, jobs::Priority::Control,
            [this, root = directory, targets, id, check, generation](std::stop_token stop) -> jobs::Delivery {
                QJsonObject checked;
                const auto shortcutError = shortcuts::preflight(root, targets, &checked);
                if (stop.stop_requested()) return {};
                return [this, id, check, generation, shortcutError, checked] {
                    pending.remove(check);
                    if (!sink.awaitingCheck(check))
                        return;
                    actions::Dispatcher::Launch launch;
                    if (canLaunch(id) && sources.constFind(id)->generation == generation) {
                        commandResult(id + "/shortcutError", shortcutError);
                        if (shortcutError.isEmpty())
                            launch = launchAction(id, generation, checked);
                    }
                    if (!sink.finishCheck(check, std::move(launch), clock.elapsed()))
                        failedOutput();
                    else
                        schedule();
                };
            })) {
            pending.remove(check);
            reject("Cannot check macro targets right now. Try again.");
        }
    }
    // The assignment source remains independent from the script's output
    // owner. Invalidate the ticket first, including during a scheduled wait.
    bool retire(const QString &id)
    {
        status.remove(id + "/scriptRunning");
        status.remove(id + "/scriptLog");
        if (status.remove(id + "/scriptMacro") && !sink.playing(id)) status.remove(id + "/playing");
        status.remove(id + "/scriptError");
        auto it = sources.find(id);
        if (it == sources.end()) return true;
        it->ticket = 0;
        it->program = {};
        auto previous = std::exchange(it->run, {});
        return !previous || previous->stop();
    }
    void arm(const QString &id)
    {
        auto it = sources.find(id);
        if (it == sources.end() || it->run || !started || !unlocked || paused.contains(id) ||
            suspended.contains(id) || settle.isActive() || it->program.id.isEmpty()) return;
        const bool mouse = it->program.mouse;
        if (mouse ? !status.value(id + "/software").toBool() : !it->events || !grants.contains(id)) return;
        const auto ticket = it->ticket = ++nextTicket;
        auto current = [this, id, ticket, mouse, profile = active] {
            const auto src = sources.constFind(id);
            return src != sources.cend() && src->ticket == ticket && unlocked && started &&
                   !suspended.contains(id) && !paused.contains(id) && profile == active &&
                   (mouse ? status.value(id + "/software").toBool() : grants.contains(id) && src->events);
        };
        auto run = std::make_shared<scripts::Run>(sink, it->program, current,
            [this,id,ticket](const QString &issue, const QString &log, bool lost) {
                auto src = sources.find(id);
                if (src == sources.end() || src->ticket != ticket) return;
                if (issue.isEmpty()) {
                    status[id + "/scriptRunning"] = src->program.name;
                    if (!log.isEmpty()) status[id + "/scriptLog"] = log;
                } else {
                    suspended.insert(id);
                    status[id + "/scriptPaused"] = true;
                    status.remove(id + "/scriptRunning");
                    status[id + "/scriptError"] = issue;
                }
                const auto macro = src->run->playingName();
                if (macro.isEmpty()) {
                    if (status.remove(id + "/scriptMacro") && !sink.playing(id)) status.remove(id + "/playing");
                } else {
                    status[id + "/scriptMacro"] = macro;
                    status[id + "/playing"] = true;
                }
                if (lost) QMetaObject::invokeMethod(this, [this] { failedOutput(); }, Qt::QueuedConnection);
                changed();
            }, scriptSlot);
        it->run = run;
        run->start();
    }
    void failedOutput()
    {
        const auto reason = sink.error();
        reconnecting.clear();
        settle.stop();
        playback.stop();
        started = false;
        sink.stop();
        stopText();
        // A failed release destroys *both* output devices. Mute all sources
        // now, but retire the notifier after its current callback returns.
        auto ids = sources.keys();
        for (const auto &id : std::as_const(grants))
            if (work.contains(id) && !ids.contains(id))
                ids.append(id);
        for (const auto &id : ids) {
            setSelector(id, false);
            cancel(id);
            retire(id);
            paused.insert(id);
            if (auto it = sources.find(id); it != sources.end()) {
                it->held.cancel();
                it->direct.clear();
            }
            status.remove(id + "/actionStatus");
            status.remove(id + "/playing");
            status[id + "/actionError"] = reason + (grants.contains(id)
                ? QStringLiteral(" Retry in Assignments.")
                : QStringLiteral(" Choose Use buttons and rate to retry."));
            if (grants.contains(id))
                queue(id, false);
        }
        QMetaObject::invokeMethod(this, [this, ids] {
            for (const auto &id : ids)
                if (paused.contains(id)) {
                    detach(id);
                    if (!grants.contains(id))
                        restoreButtons(id);
                }
            if (wheelChanged) wheelChanged();
            changed();
        }, Qt::QueuedConnection);
    }
    void release(const QString &id)
    {
        if (auto it = sources.find(id); it != sources.end())
            it->direct.clear();
        setSelector(id, false);
        const bool timed = playback.isActive() || status.contains(id + "/playing");
        if (!retire(id) || !sink.release(id))
            failedOutput();
        else if (timed)
            schedule();
        auto it = sources.find(id);
        if (it != sources.end()) {
            it->held.cancel();
            it->generation = 0;
        }
        status.remove(id + "/audioCycleError");
        status.remove(id + "/shortcutError");
        status.remove(id + "/textError");
        status.remove(id + "/textBound");
    }
    void detach(const QString &id)
    {
        auto it = sources.find(id);
        if (it == sources.end())
            return;
        if (grants.contains(id)) {
            it->held.cancel();
            interruptedRows.insert(id, it->held);
        }
        sources.erase(it);
    }
    void remove(const QString &id)
    {
        release(id);
        if (id == textOwner)
            stopText();
        detach(id);
        status.remove(id + "/actionStatus");
        // A pending worker may have observed ready endpoints. Keep them
        // alive until its source is armed, cancelled or released.
        if (sources.isEmpty() && work.isEmpty() && reconnecting.isEmpty()) {
            started = false;
            settle.stop();
            sink.stop();
        }
    }
    void fail(const QString &id, const QString &reason)
    {
        cancel(id);
        remove(id);
        paused.insert(id);
        status[id + "/actionError"] = reason;
        if (grants.contains(id))
            queue(id, false);
        else
            QMetaObject::invokeMethod(this, [this, id] {
                if (paused.contains(id))
                    restoreButtons(id);
            }, Qt::QueuedConnection);
        changed();
    }
    void ensure(const QString &id)
    {
        if (paused.contains(id))
            return;
        if (!unlocked) {
            status[id + "/actionStatus"] = "Paused while locked";
            return;
        }
        if (!started) {
            if (!sink.start()) {
                fail(id, sink.error());
                return;
            }
            // Allow udev and the compositor to discover both virtual devices.
            // Ignore keys already down at the end of this interval.
            started = true;
            settle.start(1000);
        }
        status[id + "/actionStatus"] = settle.isActive() ? "Preparing virtual input…" : "Active · " + active;
        if (sources.constFind(id)->map.hasText())
            status[id + "/textBound"] = true;
        else
            status.remove(id + "/textBound");
        if (const auto run = sources.constFind(id)->run) run->recheck(false);
        else arm(id);
    }
    void queue(const QString &id, bool run, bool interrupted = false, const QString &watchEndpoint = {})
    {
        cancel(id);
        const auto token = std::make_shared<std::atomic_bool>(false);
        work.insert(id, token);
        const bool ready = started && !settle.isActive();
        pool.start([this, id, token, profile = run ? active : QString{}, inputs = settings, ready, interrupted, watchEndpoint] {
            if (*token)
                return;
            actions::Map map;
            scripts::Program program;
            FnSource fn;
            QString problem;
            auto &lease = leases[id];
            try {
                if (interrupted) {
                    lease.disconnect(keyboardEndpoint(id, false, watchEndpoint.isEmpty() ? lease.endpoint : watchEndpoint));
                } else {
                    map = lease.sync(directory, profile, inputs, id, ready, *token, program, fn);
                    if (lease.link == RowLease::Link::Replaced)
                        throw QStringLiteral("Keyboard reconnected. Retry F-row control.");
                }
            } catch (const QString &failure) {
                problem = failure;
                if (lease.diversion.active()) {
                    try {
                        lease.stop();
                    } catch (const QString &) {
                        problem += " Could not release the F row.";
                    }
                }
                if (lease.diversion.pending())
                    problem += " F-row release unconfirmed. Reconnect before retrying.";
            }
            const auto endpoint = lease.endpoint;
            const int feature = lease.diversion.active();
            // Never reacquire after an uncertain release.
            const auto link = interrupted || lease.diversion.pending() ? RowLease::Link::Present : lease.link;
            if (!feature && !lease.diversion.pending())
                leases.remove(id);
            QMetaObject::invokeMethod(this, [this, id, token, profile, map, problem, endpoint, fn, feature, link, program, interrupted] {
                if (*token)
                    return;
                // Follow the same release path as a disconnected event
                // stream. One delayed attempt covers an early inventory
                // update. A second loss must wait for another device event.
                if (link == RowLease::Link::Replaced && !reconnecting.contains(id) && !paused.contains(id)) {
                    interruptRow(id);
                    return;
                }
                const bool fnUnavailable = link == RowLease::Link::FnOff || link == RowLease::Link::FnTimeout;
                // A slot announcement can precede stable Fn state. Keep the
                // virtual endpoints for one more read after a clean release.
                // Removing the handoff marker consumes the only retry. A new
                // profile, lock or revocation cancels this job's token.
                if (fnUnavailable && unlocked && grants.contains(id) && reconnecting.remove(id)) {
                    status[id + "/actionStatus"] = "Checking Fn inversion…";
                    QTimer::singleShot(1250, this, [this, id, token] {
                        if (!*token && unlocked && grants.contains(id) && !paused.contains(id))
                            queue(id, true);
                    });
                    changed();
                    return;
                }
                work.remove(id);
                const auto before = status;
                if (!interrupted || !problem.isEmpty())
                    reconnecting.remove(id);
                if (!problem.isEmpty()) {
                    remove(id);
                    paused.insert(id);
                    if (fnUnavailable)
                        waitingForFn.insert(id);
                    else if (link != RowLease::Link::Present)
                        absent.insert(id);
                    status[id + "/actionError"] = problem;
                    if (link == RowLease::Link::FnOff && unlocked && grants.contains(id)) {
                        try {
                            fnWatches[id] = std::make_shared<RowEvents>(fn, 0, nullptr,
                                [this, id, endpoint = fn.endpoint](bool recheck) {
                                    fnWatches.remove(id);
                                    if (recheck && waitingForFn.remove(id)) {
                                        if (invalidateFn)
                                            invalidateFn(id);
                                        queue(id, false, true, endpoint);
                                    }
                                });
                        } catch (const QString &) {
                            // Explicit Refresh and real attachment changes still work.
                        }
                    }
                } else if (interrupted) {
                    // Only a confirmed release or a vanished attachment
                    // permits automatic recovery. Reopen after enumeration
                    // settles even if the hotplug event came before EOF.
                    absent.insert(id);
                    rowReconnect();
                } else if (profile.isEmpty() || !map.custom) {
                    remove(id);
                    if (grants.contains(id) && !paused.contains(id))
                        status[id + "/actionStatus"] = unlocked ? "No active assignments" : "Paused while locked";
                } else {
                    auto &source = sources[id];
                    if (interruptedRows.contains(id))
                        source.held = interruptedRows.take(id);
                    if (source.map != map || source.endpoint != endpoint)
                        release(id);
                    if (paused.contains(id))
                        return;
                    if (source.program != program && !retire(id)) return failedOutput();
                    source.program = program;
                    source.map = map;
                    source.commandsPending = false;
                    if (source.endpoint != endpoint) {
                        if (textOwner == id)
                            stopText();
                        source.events.reset();
                    }
                    source.endpoint = endpoint;
                    if (feature && !source.events) {
                        try {
                            source.events = std::make_shared<RowEvents>(fn, feature,
                                [this, id](int mask) { update(id, mask); },
                                [this, id](bool disconnected) {
                                    if (disconnected)
                                        interruptRow(id);
                                    else
                                        fail(id, "Invalid keyboard report. Check the connection and retry.");
                                });
                        } catch (const QString &error) {
                            fail(id, error);
                            return;
                        }
                    }
                    ensure(id);
                    if (!feature && started && !settle.isActive())
                        queue(id, true);
                }
                if (before != status)
                    changed();
            });
        });
    }
public:
    QSet<QString> grants;
    std::function<void()> rowReconnect;
    std::function<void(const QString &)> invalidateFn;
    std::function<void(const QString &)> restoreButtons;
    std::function<void()> wheelChanged;
    std::function<void(const QString &)> shiftChanged;
    std::function<void(const QString &)> cycle;
    std::function<void(const QString &, std::function<bool()>)> battery;
    ActionRoutes(QThreadPool &pool, const QString &directory, const QString &active, const ProfileSnapshot &settings,
                 const bool &unlocked,
                 QVariantMap &status, const std::function<void()> &callback)
        : pool(pool), directory(directory), active(active), settings(settings), unlocked(unlocked), status(status), changed(callback)
    {
        clock.start();
        sink.setExternalOutput([this](const QString &id, const QStringList &targets, quint64 check, qint64) {
            prepare(id, targets, check);
        }, [this](quint64 ticket) {
            pending.remove(ticket);
        });
        playback.setSingleShot(true);
        playback.setTimerType(Qt::PreciseTimer);
        connect(&playback, &QTimer::timeout, this, [this] {
            if (!sink.advance(clock.elapsed()))
                failedOutput();
            else
                schedule();
        });
        settle.setSingleShot(true);
        connect(&settle, &QTimer::timeout, this, [this] {
            for (const auto &id : sources.keys()) {
                if (grants.contains(id))
                    queue(id, true);
                else
                    ensure(id);
            }
            if (wheelChanged) wheelChanged();
            changed();
        });
    }
    void shutdown()
    {
        settle.stop();
        playback.stop();
        sink.releaseAll();
        for (const auto &id : sources.keys()) retire(id);
        sink.stop();
        stopText();
        sources.clear();
        fnWatches.clear();
        for (const auto &job : std::as_const(work))
            *job = true;
        pool.waitForDone();
        for (auto &lease : leases) {
            try {
                if (!lease.diversion.pending())
                    lease.stop();
            } catch (const QString &) {
                qWarning("Crosspoint could not stop F-row diversion. Reconnect the keyboard.");
            }
        }
    }
    void authorize(const QSet<QString> &next)
    {
        const auto old = std::exchange(grants, next);
        for (const auto &id : old - grants) {
            interruptedRows.remove(id);
            reconnecting.remove(id);
            waitingForFn.remove(id);
            fnWatches.remove(id);
            remove(id);
            paused.remove(id);
            absent.remove(id);
            status.remove(id + "/assignments");
            status.remove(id + "/actionError");
            queue(id, false);
        }
        for (const auto &id : grants - old) {
            status[id + "/assignments"] = true;
            retry(id);
        }
        changed();
    }
    void reconnected()
    {
        // The enclosing device refresh will queue the new attempt.
        for (const auto &id : std::exchange(absent, {})) {
            paused.remove(id);
            status.remove(id + "/actionError");
        }
    }
    void interruptRow(const QString &id)
    {
        if (invalidateFn)
            invalidateFn(id);
        if (waitingForFn.remove(id)) {
            fnWatches.remove(id);
            absent.insert(id);
            return;
        }
        if (!grants.contains(id) || paused.contains(id) || (!sources.contains(id) && !work.contains(id)))
            return;
        cancel(id);
        if (started && unlocked)
            reconnecting.insert(id);
        remove(id);
        // A failed virtual key release also pauses the other sources.
        // Do not turn that failure into an automatic transport retry.
        if (paused.contains(id))
            return;
        paused.insert(id);
        status[id + "/actionStatus"] = "Waiting for the keyboard…";
        queue(id, false, true);
        changed();
    }
    void mute(const QString &id)
    {
        if (!grants.contains(id))
            return;
        cancel(id);
        release(id);
        if (auto it = sources.find(id); it != sources.end())
            it->map = {};
    }
    void retry(const QString &id)
    {
        if (!grants.contains(id))
            return;
        waitingForFn.remove(id);
        fnWatches.remove(id);
        paused.remove(id);
        absent.remove(id);
        status.remove(id + "/actionError");
        status[id + "/actionStatus"] = unlocked ? "Checking F row…" : "Paused while locked";
        queue(id, unlocked);
        changed();
    }
    void fnChecked(const QString &id, const std::optional<fnRow::State> &state, bool applied)
    {
        if (!grants.contains(id))
            return;
        // Never clear an unrelated pause, especially a failed release.
        if (waitingForFn.contains(id)) {
            if (state && state->inverted)
                retry(id);
            else
                status[id + "/actionError"] = state
                    ? RowLease::fnOffMessage()
                    : QStringLiteral("Assignments paused. Refresh Fn row to check the keyboard.");
        } else if ((applied || (state && !state->inverted)) && !paused.contains(id)) {
            queue(id, unlocked);
        }
    }
    void scriptPause(const QString &id, bool pause)
    {
        if (pause) {
            suspended.insert(id);
            status[id + "/scriptPaused"] = true;
        } else {
            suspended.remove(id);
            status.remove(id + "/scriptPaused");
        }
        if (!retire(id)) failedOutput();
        changed();
    }
    void invalidateCommands(const QSet<QString> &panels)
    {
        const auto changedBindings = [&](const QString &id) {
            return panels.isEmpty() || panels.contains(id + "/assignments") || panels.contains(id + "/buttons");
        };
        // A profile save can remove the last binding without changing
        // profile. Re-evaluate the need for an idle Fn listener as well.
        for (const auto &id : waitingForFn.values()) {
            if (!changedBindings(id)) continue;
            fnWatches.remove(id);
            waitingForFn.remove(id);
            paused.remove(id);
            status.remove(id + "/actionError");
        }
        for (auto it = sources.cbegin(); it != sources.cend(); ++it)
            if (changedBindings(it.key()) && it->run) it->run->recheck(true);
        // Profile saves can change a binding without switching games.
        // Retire the old tickets now, before the HID worker reloads the
        // maps. Unrelated controls stay available during that interval.
        bool launches = false;
        for (auto it = sources.begin(); it != sources.end(); ++it) {
            if (!changedBindings(it.key())) continue;
            auto &source = it.value();
            const bool usesLaunch = source.map.hasLaunch();
            if (usesLaunch) {
                source.direct.clear();
                source.commandsPending = true;
                source.generation = 0;
                launches |= usesLaunch;
            }
        }
        if (launches) {
            if (!sink.cancelLaunches())
                failedOutput();
            else
                schedule();
        }
    }
    void refresh(bool switching = false, const QSet<QString> &panels = {})
    {
        if (switching || !unlocked)
            resetFnWaiters();
        if (switching) {
            clearSelectors();
            if (!sink.releaseAll())
                failedOutput();
            for (const auto &id : sources.keys()) {
                release(id);
                sources[id].map = {};
            }
        }
        for (const auto &id : std::as_const(grants))
            if (!paused.contains(id) && (panels.isEmpty() || panels.contains(id + "/assignments")))
                queue(id, unlocked);
    }
    void screenChanged()
    {
        clearSelectors();
        if (!unlocked) {
            reconnecting.clear();
            if (!sink.releaseAll())
                failedOutput();
            stopText();
        }
        for (const auto &id : sources.keys()) {
            if (grants.contains(id))
                remove(id);
            else {
                release(id);
                ensure(id);
            }
        }
        if (!unlocked) {
            settle.stop();
            sink.stop();
            started = false;
        }
        refresh();
        changed();
    }
    void interruptMouse(const QString &id)
    {
        if (started && unlocked && sources.contains(id) && !paused.contains(id))
            reconnecting.insert(id);
        remove(id);
    }
    void stopMouse(const QString &id, bool keepError = false)
    {
        reconnecting.remove(id);
        remove(id);
        paused.remove(id);
        if (!keepError)
            status.remove(id + "/actionError");
    }
    void allowText(const QString &id, bool enable)
    {
        if (id.isEmpty())
            return;
        if (!enable) {
            if (textOwner == id) {
                stopText();
                changed();
            }
            return;
        }
        if (!unlocked || !started || !sources.contains(id) || paused.contains(id) || !status.contains(id + "/textBound") ||
            !(grants.contains(id) || status.value(id + "/software").toBool()))
            return commandResult(id + "/textError", "Activate a profile with text assigned on this device first.");
        if (!textOwner.isEmpty()) {
            if (textOwner != id)
                commandResult(id + "/textError", "Stop text on the other device first.");
            return;
        }
        textOwner = id;
        status["textOwner"] = id;
        status.remove(id + "/textError");
        changed();
        text.start();
    }
    void stopAllMacros()
    {
        // The script player has its own timer but shares the physical
        // outputs. Lift all macro keys together before retiring its timer.
        if (!sink.cancelAllMacros(*scriptSlot))
            return failedOutput();
        for (const auto &id : sources.keys()) {
            const auto source = sources.constFind(id);
            if (source->run) {
                status.remove(id + "/scriptMacro");
                if (!source->run->stopMacros()) return failedOutput();
            }
        }
        schedule();
    }
    void stopMacros(const QString &id)
    {
        const auto source = sources.constFind(id);
        const auto run = source != sources.cend() ? source->run : nullptr;
        const bool playing = run && !run->playingName().isEmpty();
        if (!sink.cancelMacros(id, playing ? *scriptSlot : QString{}))
            return failedOutput();
        if (run) {
            status.remove(id + "/scriptMacro");
            if (!run->stopMacros()) return failedOutput();
        }
        schedule();
    }
    bool otherSelector(const QString &id) const
    {
        return unlocked && !paused.contains(id) && selectors.other(id);
    }
    // Project only for an attached editor. Revalidation freezes execution
    // without replaying activation. Its previous log is not a fresh reply.
    void scriptActivity(QVariantMap &report) const
    {
        for (auto it = sources.cbegin(); it != sources.cend(); ++it) {
            if (!it->run) continue;
            const auto &unit = it.key();
            const bool checking = it->run->checking();
            const auto &revision = it->program.accessRevision;
            if (!checking && !revision.isEmpty() && report.value(unit + "/scriptApproval") == revision) {
                report[unit + "/scriptRevision"] = revision;
                continue;
            }
            if (checking) report[unit + "/scriptChecking"] = true;
            for (const auto key : {"/scriptRunning", "/scriptMacro", "/scriptLog", "/scriptError"})
                report.remove(unit + key);
        }
    }
    bool ready(const QString &id, bool row) const
    {
        const auto it = sources.constFind(id);
        return unlocked && started && !settle.isActive() && !paused.contains(id) && it != sources.cend() &&
               !it->commandsPending && (row ? it->events && grants.contains(id)
                                            : !it->events && status.value(id + "/software").toBool());
    }
    bool acceptsSharedShift(const QString &id) const
    {
        const auto route = sources.constFind(id);
        return route != sources.cend() && route->map.sharedShift;
    }
    bool wantsWheel(const QString &id) const
    {
        return ready(id, false) && sources.constFind(id)->map.usesWheelInputs();
    }
    void turn(const QString &id, int detents, bool selecting)
    {
        if (!wantsWheel(id)) return;
        const auto &map = sources.constFind(id)->map;
        if (!sink.turn(id, map, detents, selecting || (map.sharedShift && selectors.other(id))))
            failedOutput();
    }
    bool sameScrollActions(const QString &id, const actions::Map &map) const
    {
        const auto it = sources.constFind(id);
        return it != sources.cend() && it->map.rotation == map.rotation &&
               it->map.shiftedRotation == map.shiftedRotation && it->map.sharedShift == map.sharedShift &&
               it->map.selectors == map.selectors;
    }
    void mouse(const QString &id, const actions::Map &map, const scripts::Program &program, bool selecting)
    {
        if (paused.contains(id))
            return;
        const bool resuming = reconnecting.remove(id);
        if (!map.custom) {
            // A pure DPI map can still supply a selector to another unit.
            // It needs no virtual input device, even with another row active.
            if (resuming || sources.contains(id)) remove(id);
            setSelector(id, unlocked && selecting);
            return;
        }
        if (sources[id].map != map)
            release(id);
        if (sources[id].program != program && !retire(id)) return failedOutput();
        sources[id].program = program;
        sources[id].map = map;
        sources[id].commandsPending = false;
        setSelector(id, unlocked && selecting);
        ensure(id);
    }
    void update(const QString &id, int mask, const actions::Buttons *report = nullptr)
    {
        const bool allowed = unlocked && !paused.contains(id) &&
            (report ? status.value(id + "/software").toBool() : grants.contains(id));
        if (report) setSelector(id, allowed && report->shifts);
        auto it = sources.find(id);
        if (it == sources.end())
            return;
        // The mouse listener supplies fresh physical edges even during
        // virtual device discovery. A diverted F row must wait for its sink.
        using actions::Dispatch;
        const auto mode = !allowed || !started ? Dispatch::Blocked
                        : settle.isActive() ? Dispatch::DeviceOnly : Dispatch::All;
        const bool ready = mode == Dispatch::All;
        const auto edges = report ? it->held.dispatch(*report, it->map, mode)
                                  : it->held.update(mask, it->map, ready, selectors.other(id));
        if (!report) setSelector(id, ready && it->held.selecting());
        if (edges.isEmpty())
            return;
        // Capture the source before any callbacks can replace its map. A
        // reconnect may reuse both the device ID and the profile name.
        if (!it->generation)
            it->generation = ++serial;
        const auto current = [self = QPointer<ActionRoutes>(this), id, profile = active, generation = it->generation, mode] {
            return self && self->active == profile && self->ownsRoute(id) &&
                   (mode == Dispatch::DeviceOnly || !self->settle.isActive()) &&
                   self->sources.constFind(id)->generation == generation;
        };
        bool timed = playback.isActive() || sink.playing(id), advance = false, checkCharge = false;
        QStringList requests;
        QList<actions::Audio> devices;
        for (const auto &edge : edges) {
            if (edge.script) {
                if (const auto run = it->run; run && ready)
                    run->edge(actions::scriptNumber(edge.bit), edge.script > 0);
                continue;
            }
            timed |= edge.macro.has_value() || edge.wheel != actions::Wheel::None;
            // Reject the entire macro before any earlier keys can run.
            // A grant for one device never authorizes another one.
            if (edge.macro && actions::usesText(*edge.macro) && (textOwner != id || !text.ready())) {
                if (!sink.set(id, edge.bit, {})) {
                    failedOutput();
                    return;
                }
                commandResult(id + "/textError", "Choose Allow text in Assignments to play this macro.");
                continue;
            }
            if (!sink.apply(id, edge, clock.elapsed())) {
                failedOutput();
                return;
            }
            if (edge.audio != actions::Audio::None)
                devices.append(edge.audio);
            if (!edge.shortcut.isEmpty() && current() && !sources.constFind(id)->commandsPending)
                requests.append(edge.shortcut);
            advance |= edge.device == actions::DeviceCommand::ProfileCycle;
            checkCharge |= edge.device == actions::DeviceCommand::Battery;
        }
        if (timed)
            schedule();
        // Finish the physical report before switching. Release held
        // outputs through the normal profile transition, once per report.
        if ((advance && cycle) || (checkCharge && battery) || !requests.isEmpty() || !devices.isEmpty()) {
            QMetaObject::invokeMethod(this, [this, id, profile = active, advance, checkCharge, requests, devices, current] {
                if (!current())
                    return;
                for (const auto device : devices) {
                    audio.next(device == actions::Audio::Input, current, [this, id](const QString &error) {
                        commandResult(id + "/audioCycleError", error);
                    });
                }
                const auto complete = [this, current, id, profile, advance, checkCharge] {
                    if (!current())
                        return;
                    if (checkCharge && battery)
                        battery(id, current);
                    if (advance && cycle)
                        cycle(profile);
                };
                if (requests.isEmpty())
                    return complete();
                const auto ticket = ++serial;
                auto &owner = sources[id].direct[ticket];
                owner = std::make_shared<Pending>();
                launch(owner.get(), requests, {}, [this, current, id, ticket, complete](const QString &issue) {
                    if (auto it = sources.find(id); it != sources.end())
                        it->direct.remove(ticket);
                    if (!current())
                        return;
                    commandResult(id + "/shortcutError", issue);
                    complete();
                });
            }, Qt::QueuedConnection);
        }
    }
};
}
