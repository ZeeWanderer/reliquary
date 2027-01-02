module;
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QProcess>
#include <QQueue>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <cstring>
#include <linux/input-event-codes.h>
#include <utility>

module crosspoint.livescript;
import crosspoint.scripts;
import crosspoint.dispatch;
import crosspoint.assignments;
import crosspoint.effects;
import crosspoint.scriptwire;
import crosspoint.scriptkeys;
import :playback_p;

namespace crosspoint::scripts
{
namespace
{
int key(const wire::Command &item)
{
    if (item.kind == wire::Hid)
        return hidInput(item.value);
    if (item.name[0]) {
        if (!std::memchr(item.name, 0, sizeof(item.name))) return 0;
        static const auto names = [] {
            QHash<QByteArray,int> codes{{"SPACE",KEY_SPACE}, {"ESC",KEY_ESC}, {"RETURN",KEY_ENTER},
                                        {"PGUP",KEY_PAGEUP}, {"PGDN",KEY_PAGEDOWN},
                                        {"LWIN",KEY_LEFTMETA}, {"APPKEY",KEY_COMPOSE}};
            for (const auto &extra : extraKeys) codes[extra.name] = extra.code;
            for (const auto &entry : keyboard())
                if (entry.input != KEY_FN) codes[entry.name] = entry.input;
            return codes;
        }();
        return names.value(QByteArray(item.name).toUpper());
    }
    return scanInput(item.value);
}
}

class Run::Impl final : public QObject
{
public:
    actions::Dispatcher &sink;
    const Program program;
    const QString owner = "script/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    std::function<bool()> current;
    Report report;
    QProcess *worker = nullptr;
    QElapsedTimer clock;
    QTimer watchdog, delay, check, playback;
    std::shared_ptr<QString> macroSlot;
    std::unique_ptr<ScriptPlayback> player;
    int pressed = 0;
    QQueue<int> queue;
    QByteArray bytes;
    QList<wire::Command> pending;
    bool awaiting = false, holding = false;
    int credit = 512;
    qint64 last = 0;

    Impl(actions::Dispatcher &sink, Program program, std::function<bool()> current, Report report,
         std::shared_ptr<QString> macroSlot)
        : sink(sink), program(std::move(program)), current(std::move(current)), report(std::move(report)),
          macroSlot(std::move(macroSlot))
    {
        playback.setSingleShot(true);
        playback.setTimerType(Qt::PreciseTimer);
        connect(&playback, &QTimer::timeout, this, [this] {
            if (!worker || !player || check.isActive()) return;
            if (!this->current()) return fail("Script access changed.");
            if (!player->advance(clock.elapsed())) return playbackFailed();
            schedule();
        });
        watchdog.setSingleShot(true);
        delay.setSingleShot(true);
        check.setSingleShot(true);
        connect(&check, &QTimer::timeout, this, [this] { fail("Could not verify script access. Resume to retry."); });
        delay.setTimerType(Qt::PreciseTimer);
        connect(&watchdog, &QTimer::timeout, this, [this] { fail("Script callback timed out."); });
        connect(&delay, &QTimer::timeout, this, [this] { deliver(); });
    }
    ~Impl() override { stop(); }

    bool stop()
    {
        auto *old = std::exchange(worker, nullptr);
        if (!old) return true;
        watchdog.stop();
        delay.stop();
        check.stop();
        pending.clear();
        queue.clear();
        old->disconnect(this);
        // Discard all replies from now on. Allow deactivation to run locally
        // without any further authority over input, even on a clean exit.
        if (old->state() != QProcess::NotRunning) {
            const wire::Event end{0, 0, clock.elapsed()};
            old->write(reinterpret_cast<const char *>(&end), sizeof(end));
            old->closeWriteChannel();
            connect(old, &QProcess::finished, old, &QObject::deleteLater);
            QTimer::singleShot(100, old, [old] {
                if (old->state() != QProcess::NotRunning) old->kill();
                else old->deleteLater();
            });
        } else old->deleteLater();
        const bool released = stopMacros();
        return (!holding || sink.release(owner)) && released;
    }

    void fail(QString message, bool lost = false)
    {
        if (!worker) return;
        const bool released = stop();
        report(message, {}, lost || !released);
    }

    void start()
    {
        if (worker || !current() || program.source.isEmpty()) return;
        clock.start();
        auto *p = worker = new QProcess(QCoreApplication::instance());
        p->setProcessEnvironment(QProcessEnvironment{});
        p->setWorkingDirectory("/");
        p->setUnixProcessParameters({QProcess::UnixProcessFlag::CloseFileDescriptors |
                                     QProcess::UnixProcessFlag::ResetSignalHandlers});
        connect(p, &QProcess::errorOccurred, this, [this](QProcess::ProcessError why) {
            if (why == QProcess::FailedToStart) fail("Could not start the script worker.");
        });
        connect(p, &QProcess::finished, this, [this, p] {
            const auto message = QString::fromUtf8(p->readAllStandardError()).section('\n',0,0).left(320);
            fail(message.isEmpty() ? "Script worker stopped." : message);
        });
        connect(p, &QProcess::readyReadStandardOutput, this, [this] { receive(); });
        const auto source = program.source.toUtf8();
        awaiting = true;
        watchdog.start(3000);
        p->start(QCoreApplication::applicationDirPath() + "/" CROSSPOINT_LUA,
                 {"--events", QString::number(source.size())});
        if (worker && p->write(source) != source.size()) fail("Could not send the script.");
    }
    // Profile saves can change permissions. Freeze output until the worker
    // confirms the same script and controls. Do not replay activation on
    // unrelated saves, or leave keys down indefinitely on slow storage.
    void recheck(bool pending)
    {
        if (!worker) return;
        if (pending) {
            playback.stop();
            if (!check.isActive()) check.start(1000);
        } else if (check.isActive()) {
            check.stop();
            if (player) schedule();
            if (!delay.isActive()) deliver();
        }
    }
    void edge(int number, bool down)
    {
        if (!worker) return;
        if (number < (program.mouse ? 3 : 1) || number > (program.mouse ? 11 : 12))
            return fail("Invalid input control.");
        const auto bit = 1 << number;
        if (bool(pressed & bit) == down) return;
        pressed ^= bit;
        if (queue.size() >= 64) return fail("Too many queued script events.");
        queue.enqueue(down ? number : -number);
        pump();
    }
    void pump()
    {
        if (awaiting || check.isActive() || delay.isActive() || queue.isEmpty() || !worker) return;
        if (!current()) return fail("Script access changed.");
        const wire::Event event{queue.dequeue(), unsigned(program.mouse), clock.elapsed()};
        awaiting = true;
        watchdog.start(1000);
        if (worker->write(reinterpret_cast<const char *>(&event), sizeof(event)) != sizeof(event))
            fail("Could not send the control event.");
    }
    void refill()
    {
        const auto tokens = (clock.elapsed() - last) / 4;
        credit = std::min<qint64>(512, credit + tokens);
        last += tokens * 4;
    }
    QString playingName() const { return player ? player->name() : QString{}; }
    bool stopMacros()
    {
        playback.stop();
        pending.removeIf([](const auto &item) { return item.kind == wire::Named; });
        return !player || player->abort();
    }
    void schedule()
    {
        const auto due = player->deadline();
        if (due < 0) playback.stop();
        else playback.start(int(std::max<qint64>(0, due - clock.elapsed())));
        if (player->name().isEmpty()) report({}, {}, false);
    }
    void playbackFailed()
    {
        if (credit < 0) return fail("Script exceeded the output rate.");
        if (!sink.error().isEmpty()) return fail("Macro input failed.", true);
        fail("Could not play the macro. Check for too many queued calls.");
    }
    bool allowed(const wire::Command &cmd) const
    {
        if (cmd.value || !std::memchr(cmd.name, 0, sizeof(cmd.name))) return false;
        if (cmd.action == wire::Abort) return !cmd.name[0];
        if (cmd.action < wire::Play || cmd.action > wire::Lift) return false;
        const auto name = QString::fromUtf8(cmd.name);
        if (name.isEmpty() || name.toUtf8() != cmd.name) return false;
        const auto it = program.macros.constFind(name);
        if (it == program.macros.cend()) return false;
        const int mask = requiredOutputs(it.value());
        return mask && (mask & program.outputs) == mask;
    }
    bool invoke(const wire::Command &cmd)
    {
        if (cmd.action == wire::Abort) {
            playback.stop();
            if (player && !player->abort()) return false;
            report({}, {}, false);
            return true;
        }
        if (!player)
            player = std::make_unique<ScriptPlayback>(sink, owner, macroSlot, [this](int cost) {
                refill();
                credit -= cost;
                return credit >= 0;
            });
        const auto name = QString::fromUtf8(cmd.name);
        const auto before = player->name();
        if (!player->trigger(cmd.action, name, program.macros.constFind(name).value(), clock.elapsed()))
            return false;
        if (before != player->name() && !player->name().isEmpty()) report({}, {}, false);
        schedule();
        return true;
    }
    // Check the complete event before the first output, including requests
    // that come after a wait. Charge each transition, motion report or wheel tick.
    bool validate(wire::Command &cmd, int &duration)
    {
        if (cmd.kind == wire::Wait) {
            if (cmd.value < 0 || cmd.value > 30000 - duration) return false;
            duration += cmd.value;
            return true;
        }
        if (cmd.kind == wire::Relative) {
            --credit;
            return (program.outputs & Motion) && wire::validDelta(cmd.dx()) && wire::validDelta(cmd.dy());
        }
        if (cmd.kind == wire::Wheel) {
            if (!(program.outputs & Wheel) || cmd.value < -32 || cmd.value > 32) return false;
            credit -= std::abs(cmd.value);
            return true;
        }
        if (cmd.action < wire::Press || cmd.action > wire::Tap) return false;
        credit -= cmd.action == wire::Tap ? 2 : 1;
        if (cmd.kind == wire::Button) {
            static constexpr int buttons[]{BTN_LEFT, BTN_MIDDLE, BTN_RIGHT, BTN_SIDE, BTN_EXTRA};
            if (!(program.outputs & Buttons) || cmd.value < 1 || cmd.value > 5) return false;
            cmd.value = buttons[cmd.value - 1];
            return true;
        }
        if (!(program.outputs & Keys) || (cmd.kind != wire::Key && cmd.kind != wire::Hid)) return false;
        cmd.value = key(cmd);
        return cmd.value > 0 && cmd.value < BTN_MOUSE && actions::outputCodes().contains(cmd.value);
    }
    void receive()
    {
        if (!worker || !awaiting || !current()) return fail("Script access changed.");
        bytes += worker->readAllStandardOutput();
        wire::Reply reply;
        if (bytes.size() < qsizetype(sizeof(reply))) return;
        std::memcpy(&reply, bytes.constData(), sizeof(reply));
        if (reply.count > wire::maxCommands || reply.logSize > wire::maxLog)
            return fail("Oversized script response.");
        const auto size = qsizetype(sizeof(reply) + reply.count * sizeof(wire::Command) + reply.logSize);
        if (bytes.size() < size) return;
        if (bytes.size() != size) return fail("Unexpected extra script data.");
        refill();
        int duration = 0;
        auto *ptr = bytes.constData() + sizeof(reply);
        for (unsigned i = 0; i < reply.count; ++i) {
            wire::Command cmd;
            std::memcpy(&cmd, ptr, sizeof(cmd));
            ptr += sizeof(cmd);
            if (cmd.kind == wire::Named) {
                if (!allowed(cmd)) return fail("Check the macro name and review its live access.");
                --credit;
            } else if (!validate(cmd, duration)) return fail("Script requested an unavailable action, output or delay.");
            if (credit < 0) return fail("Script exceeded the output rate.");
            pending.append(cmd);
        }
        const auto log = QString::fromUtf8(ptr, reply.logSize).right(2048);
        watchdog.stop();
        bytes.clear();
        awaiting = false;
        report({}, log, false);
        deliver();
    }
    void deliver()
    {
        if (check.isActive()) return;
        while (worker && !pending.isEmpty()) {
            if (!current()) return fail("Script access changed.");
            const auto cmd = pending.takeFirst();
            if (cmd.kind == wire::Wait) {
                delay.start(cmd.value);
                return;
            }
            if (cmd.kind == wire::Named) {
                if (!invoke(cmd)) return playbackFailed();
                continue;
            }
            if (cmd.kind == wire::Relative) {
                if ((cmd.dx() || cmd.dy()) && !sink.moveRelative(cmd.dx(), cmd.dy()))
                    return fail("Pointer motion failed.", true);
                continue;
            }
            if (cmd.kind == wire::Wheel) {
                for (int i = 0; i < std::abs(cmd.value); ++i)
                    if (!sink.tick(cmd.value > 0 ? actions::Wheel::Up : actions::Wheel::Down))
                        return fail("Wheel output failed.", true);
                continue;
            }
            holding = true;
            if ((cmd.action != wire::Release && !sink.set(owner, cmd.value, {cmd.value})) ||
                (cmd.action != wire::Press && !sink.set(owner, cmd.value, {})))
                return fail("Script input failed.", true);
        }
        pump();
    }
};

Run::Run(actions::Dispatcher &sink, Program program, std::function<bool()> current, Report report,
         std::shared_ptr<QString> macroSlot)
    : impl(std::make_unique<Impl>(sink, std::move(program), std::move(current), std::move(report), std::move(macroSlot))) {}
Run::~Run() = default;
void Run::start() { impl->start(); }
void Run::recheck(bool pending) { impl->recheck(pending); }
void Run::edge(int number, bool down) { impl->edge(number, down); }
bool Run::stop() { return impl->stop(); }
QString Run::playingName() const { return impl->playingName(); }
bool Run::stopMacros() { return impl->stopMacros(); }
bool Run::running() const { return impl->worker; }
bool Run::checking() const { return impl->check.isActive(); }
}
