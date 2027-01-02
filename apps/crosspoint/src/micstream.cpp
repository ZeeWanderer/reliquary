module;
#include <QByteArray>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <csignal>
#include <fcntl.h>
#include <functional>
#include <memory>
#include <stop_token>
#include <sys/prctl.h>
#include <unistd.h>
#include <utility>

module crosspoint.micstream;
import crosspoint.mixer;
import reliquary.jobs;

namespace crosspoint::audio
{
namespace
{
constexpr qsizetype blockBytes = 2400 * sizeof(float);
struct Target {
    qint64 serial;
    QString program;
};
Target resolve(const QString &usbPath, bool input)
{
    const auto program = QStandardPaths::findExecutable("pw-cat");
    if (program.isEmpty())
        throw QStringLiteral("Install pw-cat to use headset audio.");
    return {headsetTestTarget(usbPath, input), program};
}
}

class MicStream::Impl
{
public:
    Impl(std::function<void(QByteArray)> receive, std::function<void(QString)> notify)
        : captured(std::move(receive)), finished(std::move(notify)) {}
    ~Impl() { stop(); }

    void start(const QString &path, bool input, std::function<QByteArray()> pull = {})
    {
        stop();
        next = std::move(pull);
        active = std::make_unique<QObject>();
        process = new QProcess;
        watchdog = new QTimer(process);
        watchdog->setSingleShot(true);
        QObject::connect(watchdog, &QTimer::timeout, active.get(), [this] {
            finish("Headset audio stalled. Check the receiver and retry.");
        });
        watchdog->start(3200);
        // Query on every new take and playback. Only the per-operation
        // context may turn the result into a stream, even after a fast retry.
        namespace jobs = reliquary::jobs;
        if (!jobs::submit(active.get(), "crosspoint.mic.resolve", jobs::Lane::Io, jobs::Priority::Control,
            [this, path, input](std::stop_token) -> jobs::Delivery {
                try {
                    const auto target = resolve(path, input);
                    return [this, input, target] { open(target, input); };
                } catch (const QString &error) {
                    return [this, error] { finish(error); };
                }
            }))
            QTimer::singleShot(0, active.get(), [this] { finish("Headset audio is busy. Try again."); });
    }

    void stop()
    {
        if (!active)
            return;
        active.reset();
        next = {};
        tail.clear();
        watchdog->stop();
        auto *child = std::exchange(process, nullptr);
        if (child->state() == QProcess::NotRunning)
            return child->deleteLater();
        // Never wait on the editor thread, including when stopped from the
        // capture callback or while exec is still pending.
        QObject::connect(child, &QProcess::finished, child, &QObject::deleteLater);
        QObject::connect(child, &QProcess::errorOccurred, child, [child](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                child->deleteLater();
        });
        child->kill();
    }

private:
    std::function<void(QByteArray)> captured;
    std::function<void(QString)> finished;
    std::function<QByteArray()> next;
    std::unique_ptr<QObject> active;
    QProcess *process = nullptr;
    QTimer *watchdog = nullptr;
    QByteArray tail;

    void finish(QString error)
    {
        stop();
        if (auto notify = finished)
            notify(std::move(error));
    }

    void open(const Target &target, bool input)
    {
        if (target.serial <= 0 || target.program.isEmpty())
            return finish("Check the headset audio connection.");
        process->setStandardErrorFile(QProcess::nullDevice());
        process->setChildProcessModifier([parent = getpid(), input] {
            if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent)
                _exit(1);
            // A normal Linux pipe can hold several hundred milliseconds.
            // Keep at most one page ahead of the next audible edit.
            if (!input)
                fcntl(STDIN_FILENO, F_SETPIPE_SZ, 4096);
        });
        QObject::connect(process, &QProcess::errorOccurred, active.get(), [this] {
            finish("Could not stream audio. Check the receiver and audio access.");
        });
        QObject::connect(process, &QProcess::finished, active.get(), [this, input](int code, QProcess::ExitStatus status) {
            if (input || code || status != QProcess::NormalExit || next || process->bytesToWrite())
                return finish("The headset stream ended unexpectedly. Reconnect and retry.");
            finish({});
        });
        if (input) {
            QObject::connect(process, &QProcess::readyReadStandardOutput, active.get(), [this] {
                auto bytes = process->readAllStandardOutput();
                if (!tail.isEmpty())
                    bytes.prepend(tail);
                const auto count = bytes.size() - bytes.size() % qsizetype(sizeof(float));
                tail = bytes.sliced(count);
                if (!count)
                    return;
                watchdog->start();
                bytes.truncate(count);
                if (auto receive = captured)
                    receive(std::move(bytes));
            });
        } else {
            QObject::connect(process, &QProcess::started, active.get(), [this] { write(); });
            QObject::connect(process, &QProcess::bytesWritten, active.get(), [this] {
                watchdog->start();
                if (!process->bytesToWrite() && next)
                    write();
            });
        }
        watchdog->start(2000);
        process->start(target.program, {input ? "-r" : "-p", "--raw", "--format", "f32", "--rate", "48000",
            "--channels", "1", "--channel-map", "MONO", "--latency", "256", "--target", QString::number(target.serial),
            "-P", "{node.name=crosspoint_mic_test node.dont-move=true node.dont-reconnect=true "
                  "node.dont-fallback=true media.name=Crosspoint}", "-"},
            input ? QIODevice::ReadOnly : QIODevice::WriteOnly);
    }

    void write()
    {
        // The producer may stop or replace this stream during the call.
        const QPointer<QObject> current(active.get());
        auto supply = std::exchange(next, {});
        const auto bytes = supply ? supply() : QByteArray{};
        if (!current)
            return;
        if (bytes.isEmpty()) {
            process->closeWriteChannel();
            return;
        }
        next = std::move(supply);
        if (bytes.size() > blockBytes || bytes.size() % sizeof(float) || process->write(bytes) != bytes.size())
            finish("Cannot play this microphone test. Record another take.");
    }
};

MicStream::MicStream(std::function<void(QByteArray)> captured, std::function<void(QString)> finished)
    : impl(std::make_unique<Impl>(std::move(captured), std::move(finished))) {}
MicStream::~MicStream() = default;
void MicStream::record(const QString &usbPath) { impl->start(usbPath, true); }
void MicStream::play(const QString &usbPath, std::function<QByteArray()> next)
{
    impl->start(usbPath, false, std::move(next));
}
void MicStream::stop() { impl->stop(); }
}
