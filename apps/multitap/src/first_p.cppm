module;
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <array>
#include <csignal>
#include <cstdio>
#include <cstdint>
#include <ctime>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

module multitap.steam:first_p;
import multitap.gamepad;
import multitap.livepad;
import reliquary.steamgames;

namespace multitap::live
{
// Only the worker owns this private socket. Do not expose any of its values
// via the JSON status, the session bus, command arguments or diagnostics.
class FirstPad {
    QProcess observer;
    pad::Channel link;
    bool started = false;
    bool confirmed = false, readDuringTest = false;
    uint64_t version = 0;
    pad::Report last;
    struct Sample {
        uint64_t sent, first, version;
        unsigned overrides, buttons;
        pad::Stick axes[2];
    };
    static_assert(sizeof(Sample) == 48);

    static int verifiedOwner(const auto &window)
    {
        const auto ownerPid = window.processId();
        // Window properties alone are untrusted. Match Wine's executable
        // mapping to the file in this Steam installation.
        const auto folder = reliquary::steamgames::gameDirectory(window.steamRoot(), QString::number(pad::trialApp));
        if (folder.isEmpty() || !window.running()) return 0;
        const QByteArray image = "/" + QByteArray(pad::trialExecutable);
        const auto proc = "/proc/" + QByteArray::number(ownerPid);
        struct stat program{}, owner{};
        if (stat(folder.toUtf8() + image, &program) || !S_ISREG(program.st_mode) ||
            stat(proc, &owner) || owner.st_uid != getuid()) return 0;
        QFile maps(proc + "/maps");
        if (!maps.open(QIODevice::ReadOnly)) return 0;
        bool game = false, proton = false;
        while (true) {
            const auto line = maps.readLine();
            if (line.isEmpty()) break;
            if (line.contains(" r-xp ") && line.endsWith("/x86_64-unix/lsteamclient.so\n")) proton = true;
            // Relocated PE text can be anonymous. Check the file-backed image header.
            if (!line.contains(" 00000000 ") || !line.endsWith(image + '\n')) continue;
            // On Btrfs the maps device can be the filesystem while stat
            // reports the subvolume. Compare both files via stat instead.
            unsigned long long ino;
            int path = 0;
            struct stat mapped{};
            if (std::sscanf(line.constData(), "%*s %*s %*s %*s %llu %n", &ino, &path) == 1 &&
                ino == program.st_ino && path && line[path] == '/' &&
                !stat(proc + "/root" + line.mid(path).trimmed(), &mapped) &&
                mapped.st_dev == program.st_dev && mapped.st_ino == program.st_ino) game = true;
        }
        return game && proton && window.running() ? int(ownerPid) : 0;
    }

  protected:
    // A failed handshake can leave the game stopped even though start()
    // returns false. Arm cleanup at child launch, never earlier.
    static void recoverOnLaunch(QProcess &child, bool &pending)
    {
        QObject::connect(&child, &QProcess::started, &child, [&pending] { pending = true; });
    }

  public:
    static bool available() { return !access("/usr/bin/gdb", X_OK); }

    bool start(const auto &game, const auto &reader, bool &startupPending)
    {
        const auto owner = verifiedOwner(game);
        if (owner <= 1 || !available()) return false;
        QFile profile(":/pad/launch.py"), controller(":/pad/controller.py");
        if (!profile.open(QIODevice::ReadOnly) || !controller.open(QIODevice::ReadOnly)) return false;
        // The restricted trial retains its six-call profile and also checks
        // the mapped methods against the installed file.
        const auto script = QString::fromUtf8("python __name__='multitap'\n" + profile.readAll() +
                                              "\n" + controller.readAll());
        int fds[2];
        if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, fds)) return false;
        link.fd = fds[0];
        const auto parent = getpid();
        observer.setChildProcessModifier([fd = fds[1], parent] {
            if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent ||
                dup2(fd, 3) < 0 || fcntl(3, F_SETFD, 0)) _exit(2);
        });
        QProcessEnvironment env;
        env.insert("PATH", "/usr/bin:/bin");
        env.insert("HOME", "/nonexistent");
        env.insert("LC_ALL", "C.UTF-8");
        observer.setProcessEnvironment(env);
        observer.setStandardOutputFile(QProcess::nullDevice());
        observer.setStandardErrorFile(QProcess::nullDevice());
        // No startup files, remote symbols, loader breakpoints, scratch
        // instructions, inferior function calls or writes to target memory.
        QStringList args{"--nx", "--batch", "--quiet"};
        for (auto setting : {"debuginfod enabled off", "auto-load off", "non-stop on",
                             "may-write-memory off", "may-call-functions off", "auto-solib-add off",
                             "sysroot /nonexistent", "displaced-stepping off"})
            args << "-iex" << ("set " + QString::fromLatin1(setting));
        args << "-p" << QString::number(owner) << "-ex" << script;
        recoverOnLaunch(observer, startupPending);
        observer.start("/usr/bin/gdb", args, QIODevice::ReadOnly);
        close(fds[1]);
        if (!observer.waitForStarted(500) || !game.running()) return false;
        const auto actions = reader.manifest();
        static_assert(sizeof(actions) == 13 * sizeof(Handle));
        return ::send(link.fd, actions.data(), sizeof(actions), MSG_NOSIGNAL | MSG_DONTWAIT) == sizeof(actions);
    }

    bool alive() { return observer.state() == QProcess::Running && !observer.waitForFinished(0); }
    bool ready()
    {
        if (started) return true;
        char reply[6];
        const auto n = recv(link.fd, reply, sizeof(reply), MSG_DONTWAIT);
        started = n == 5 && QByteArrayView(reply, n) == "ready";
        return started;
    }

    bool send(Handle handle, unsigned overrides, const pad::State &state, pad::Report &report)
    {
        // A reader can see three active pads even when the game polls none
        // of their actions. Require a return from this exact set of sources.
        bool changed = report.controllers != last.controllers || report.ready != last.ready;
        for (unsigned i = 0; i < report.controllers; ++i) {
            const auto &now = report.devices[i], &then = last.devices[i];
            changed |= now.generation != then.generation || now.contributing != then.contributing;
        }
        // A pre-test read still confirms live sharing, but cannot count
        // toward a new timed check, even if the roster is unchanged.
        if (changed || (report.sampled && report.sampled != last.sampled)) {
            ++version;
            if (changed) confirmed = false;
            readDuringTest = false;
            last = report;
        }
        last.sampled = report.sampled;
        uint64_t applied;
        while (recv(link.fd, &applied, sizeof(applied), MSG_DONTWAIT) == sizeof(applied)) {
            if (applied != version || !handle) continue;
            confirmed = true;
            readDuringTest = report.sampled != 0;
        }
        if (confirmed && handle)
            report.route = report.sampled && readDuringTest ? pad::Route::AppliedInTest : pad::Route::Applied;
        timespec t{};
        clock_gettime(CLOCK_MONOTONIC, &t);
        Sample data{uint64_t(t.tv_sec) * 1000000000 + uint64_t(t.tv_nsec), handle, version,
                    overrides, state.pressed, {state.axes[0], state.axes[1]}};
        return ::send(link.fd, &data, sizeof(data), MSG_NOSIGNAL | MSG_DONTWAIT) == sizeof(data);
    }

    ~FirstPad()
    {
        link.close();
        if (observer.state() != QProcess::NotRunning && !observer.waitForFinished(300)) {
            observer.kill();
            observer.waitForFinished(300);
        }
    }
};
}
