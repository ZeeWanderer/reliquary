module;
#include <QByteArray>
#include <QDBusUnixFileDescriptor>
#include <QElapsedTimer>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <csignal>
#include <fcntl.h>
#include <functional>
#include <memory>
#include <sys/prctl.h>
#include <unistd.h>
#include <utility>

module crosspoint.screencast;
import crosspoint.portal;

namespace crosspoint
{
class ScreenCast::Impl final : public QObject
{
public:
    class Session;
    Impl(Frames frames, Status status) : frames(std::move(frames)), status(std::move(status)) {}
    void stop();
    Session *session = nullptr;
    Frames frames;
    Status status;
};

class ScreenCast::Impl::Session final : public QObject
{
public:
    Session(Impl &owner, Purpose purpose) : QObject(&owner), owner(owner), reference(purpose == Purpose::Reference)
    {
        deadline.setSingleShot(true);
        throttle.setSingleShot(true);
        throttle.setTimerType(Qt::PreciseTimer);
        connect(&deadline, &QTimer::timeout, this, [this] { fail("No video from the selected monitor"); });
        connect(&throttle, &QTimer::timeout, this, &Session::publish);
    }

    void begin()
    {
        if (program.isEmpty())
            return fail("Install gst-launch-1.0 for screen sampling");
        QPointer<Session> guard(this);
        portal.start();
        if (guard && live())
            owner.status("Choose a monitor in Plasma");
    }

    bool sampling() const { return last.isValid() || !latest.isEmpty(); }

    void shutdown()
    {
        portal.stop();
        deadline.stop();
        throttle.stop();
        partial.clear();
        latest.clear();
        if (process && process->state() != QProcess::NotRunning) {
            // Reap asynchronously. A session can end inside readyRead or
            // while the helper is starting, including during screen lock.
            process->disconnect(this);
            process->setParent(nullptr);
            connect(process, &QProcess::finished, process, &QObject::deleteLater);
            connect(process, &QProcess::errorOccurred, process, [child = process](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart)
                    child->deleteLater();
            });
            process->kill();
        }
    }

private:
    Impl &owner;
    const bool reference;
    const QString program = QStandardPaths::findExecutable("gst-launch-1.0");
    Portal portal{Portal::Kind::Monitor,
        [this](const QDBusUnixFileDescriptor &remote, const QString &target) { launch(remote, target); },
        [this](const QString &reason) { fail(reason); },
        [this] { owner.status("Starting monitor capture"); }};
    QProcess *process = nullptr;
    QTimer deadline, throttle;
    QElapsedTimer last;
    QByteArray partial, latest;

    bool live() const { return owner.session == this; }

    void fail(const QString &reason)
    {
        if (!live())
            return;
        QPointer<Impl> client(&owner);
        owner.stop();
        client->frames({});
        if (client && !client->session)
            client->status(reason);
    }

    void launch(const QDBusUnixFileDescriptor &remote, const QString &target)
    {
        const int fd = remote.fileDescriptor();
        process = new QProcess(this);
        process->setStandardErrorFile(QProcess::nullDevice());
        process->setUnixProcessParameters(QProcess::UnixProcessFlag::DisableCoreDumps);
        process->setChildProcessModifier([fd, parent = getpid()] {
            if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent || fcntl(fd, F_SETFD, 0) < 0)
                _exit(126);
        });
        connect(process, &QProcess::readyReadStandardOutput, this, &Session::read);
        connect(process, &QProcess::errorOccurred, this, [this] { fail("Cannot run GStreamer screen capture"); });
        connect(process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
            if (!live()) return;
            if (reference && !code && exit == QProcess::NormalExit) {
                read();
                if (!live()) return;
                if (partial.isEmpty())
                    return fail("The monitor returned no picture");
                auto png = std::move(partial);
                owner.stop();
                owner.frames(png);
                return;
            }
            fail(last.isValid() ? "Sharing stopped" : "Cannot sample monitor with GStreamer and PipeWire");
        });
        deadline.start(6000);
        QStringList args{"-q", "pipewiresrc", "fd=" + QString::number(fd), target,
                         "stream-properties=props,node.dont-fallback=true,node.dont-reconnect=true"};
        if (reference) {
            // PipeWire can leave pixel aspect unspecified. Fix square
            // monitor pixels before negotiating both dimension ranges.
            args << "num-buffers=1" << "!" << "video/x-raw,pixel-aspect-ratio=1/1"
                 << "!" << "videoconvertscale" << "add-borders=false"
                 << "!" << "video/x-raw,format=RGB,width=(int)[1,832],height=(int)[1,468],pixel-aspect-ratio=1/1"
                 << "!" << "pngenc" << "snapshot=true" << "compression-level=1";
        } else {
            args << "!" << "videorate" << "drop-only=true" << "max-rate=10"
                 << "!" << "videoconvertscale" << "add-borders=false"
                 << "!" << "video/x-raw,format=RGB,width=64,height=36";
        }
        args << "!" << "fdsink" << "fd=1" << "sync=false";
        process->start(program, args, QIODevice::ReadOnly);
    }

    void read()
    {
        if (!live())
            return;
        constexpr qsizetype size = 64 * 36 * 3;
        partial.append(process->readAllStandardOutput());
        if (reference) {
            if (partial.size() > 2 * 1024 * 1024)
                fail("The monitor picture was too large");
            return; // Deliver only a complete frame from a successful process.
        }
        if (partial.size() < size)
            return;
        const auto tail = partial.size() % size;
        latest = QByteArray(partial.constData() + partial.size() - tail - size, size);
        partial = partial.right(tail);
        if (!last.isValid()) {
            deadline.stop();
            QPointer<Session> guard(this);
            owner.status("Sampling monitor");
            if (!guard || !live())
                return;
        }
        const auto wait = last.isValid() ? 100 - last.elapsed() : 0;
        if (wait <= 0)
            publish();
        else if (!throttle.isActive())
            throttle.start(int(wait));
    }

    void publish()
    {
        throttle.stop();
        if (!live() || latest.isEmpty())
            return;
        last.start();
        owner.frames(std::exchange(latest, {}));
    }
};

void ScreenCast::Impl::stop()
{
    if (auto *old = std::exchange(session, nullptr)) {
        old->shutdown();
        old->deleteLater();
    }
}

ScreenCast::ScreenCast(Frames frames, Status status)
    : impl(std::make_unique<Impl>(std::move(frames), std::move(status))) {}
ScreenCast::~ScreenCast() { stop(); }
bool ScreenCast::active() const { return impl->session; }
bool ScreenCast::sampling() const { return impl->session && impl->session->sampling(); }
void ScreenCast::stop() { impl->stop(); }
void ScreenCast::start(Purpose purpose)
{
    if (active())
        return;
    impl->session = new Impl::Session(*impl, purpose);
    impl->session->begin();
}
}
