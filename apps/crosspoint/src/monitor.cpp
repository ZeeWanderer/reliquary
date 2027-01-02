module;
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTimer>
#include <csignal>
#include <functional>
#include <memory>
#include <sys/prctl.h>
#include <unistd.h>
#include <utility>

module crosspoint.monitor;

namespace crosspoint
{
namespace
{
qint64 sinkSerial(const QByteArray &bytes, const QString &name)
{
    const auto nodes = QJsonDocument::fromJson(bytes).array();
    for (const auto &item : nodes) {
        const auto object = item.toObject();
        if (object["type"] != "PipeWire:Interface:Node")
            continue;
        const auto props = object["info"].toObject().value("props").toObject();
        if (props["node.name"] == name && props["media.class"] == "Audio/Sink")
            return props["object.serial"].toInteger();
    }
    return 0;
}

void stop(QProcess &process)
{
    if (process.state() == QProcess::NotRunning)
        return;
    const QSignalBlocker block(process);
    process.kill();
    process.waitForFinished(200);
}
}

class Monitor::Impl final : public QObject
{
public:
    bool streaming() const { return silence.isActive(); }

    explicit Impl(Monitor &monitor) : owner(monitor)
    {
        retry.setSingleShot(true);
        silence.setSingleShot(true);
        connect(&silence, &QTimer::timeout, this, [this] {
            owner.samples({});
            owner.status("Waiting for playback");
        });
        timeout.setSingleShot(true);
        confirm.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, &query, &QProcess::kill);
        connect(&retry, &QTimer::timeout, this, &Impl::follow);
        connect(&confirm, &QTimer::timeout, this, [this] {
            if (query.state() != QProcess::NotRunning)
                confirm.start(150);
            else
                inspect(true);
        });
        for (auto *process : {&events, &query, &stream}) {
            process->setStandardErrorFile(QProcess::nullDevice());
            process->setChildProcessModifier([parent = getpid()] {
                if (prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != parent)
                    _exit(1);
            });
            connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart)
                    unavailable();
            });
        }
        connect(&events, &QProcess::readyReadStandardOutput, this, &Impl::readEvents);
        connect(&events, &QProcess::finished, this, &Impl::unavailable);
        connect(&query, &QProcess::finished, this, [this](int code, QProcess::ExitStatus state) {
            timeout.stop();
            if (state != QProcess::NormalExit || code)
                return unavailable();
            const auto bytes = query.readAllStandardOutput();
            if (checkingDefault) {
                route(QJsonDocument::fromJson(bytes).array(), true);
                return;
            }
            const auto serial = sinkSerial(bytes, target);
            if (serial <= 0)
                return unavailable();
            // Never use auto-targeting: a recording stream normally connects
            // to a microphone. A passive link sleeps with the playback sink.
            stream.start(program, {"-r", "--raw", "--rate", "48000", "--format", "f32",
                "--channels", "2", "--channel-map", "FL,FR", "--latency", "1024",
                "--target", QString::number(serial), "-P", "{stream.capture.sink=true "
                "node.passive=true node.dont-fallback=true node.dont-reconnect=true "
                "node.name=crosspoint_visualizer media.name=Crosspoint}", "-"}, QIODevice::ReadOnly);
        });
        connect(&stream, &QProcess::started, this, [this] {
            owner.status("Waiting for playback");
        });
        connect(&stream, &QProcess::readyReadStandardOutput, this, [this] {
            const auto bytes = stream.readAllStandardOutput();
            if (bytes.isEmpty()) return;
            // A passive link exists while its sink sleeps. Only a run of
            // actual samples lights the editor indicators, including quiet PCM.
            const bool first = !streaming();
            silence.start(140);
            if (first)
                owner.status("Following desktop output");
            owner.samples(bytes);
        });
        connect(&stream, &QProcess::finished, this, &Impl::unavailable);
        retry.start(0);
    }

    ~Impl() override
    {
        stop(stream);
        stop(query);
        stop(events);
    }

private:
    Monitor &owner;
    QProcess events, query, stream;
    QTimer timeout, retry, confirm, silence;
    QString target, program, dump;
    QByteArray event;
    int metadata = -1;
    bool checkingDefault = false;

    void unavailable()
    {
        silence.stop();
        stop(stream);
        stop(query);
        stop(events);
        timeout.stop();
        confirm.stop();
        event.clear();
        metadata = -1;
        target.clear();
        retry.start(3000);
        owner.samples({});
        owner.status("Waiting for PipeWire output");
    }

    void follow()
    {
        if (events.state() == QProcess::NotRunning) {
            program = QStandardPaths::findExecutable("pw-cat");
            dump = QStandardPaths::findExecutable("pw-dump");
            if (program.isEmpty() || dump.isEmpty()) {
                owner.status("Install pw-cat and pw-dump for audio lighting");
                return;
            }
            // Subscribe only to default endpoint changes. Resolve the actual
            // sink separately so normal graph traffic costs nothing here.
            events.start(dump, {"-N", "-m", "-i", "2", "default"}, QIODevice::ReadOnly);
            owner.status("Waiting for desktop output");
        } else if (!target.isEmpty()) {
            inspect(false);
        }
    }

    void inspect(bool defaults)
    {
        checkingDefault = defaults;
        timeout.start(2000);
        query.start(dump, {"-N", "--", defaults ? QStringLiteral("default") : target}, QIODevice::ReadOnly);
    }

    void select(const QString &name)
    {
        confirm.stop();
        if (name == target)
            return;
        silence.stop();
        timeout.stop();
        stop(query);
        stop(stream);
        if (!target.isEmpty())
            owner.samples({});
        target = name;
        owner.status("Waiting for desktop output");
        if (!name.isEmpty())
            retry.start(60);
    }

    void readEvents()
    {
        // pw-dump emits a succession of arrays, one per update. Only the
        // outer closing bracket starts at column zero with a positive indent.
        while (events.canReadLine()) {
            const auto line = events.readLine();
            event.append(line);
            if (event.size() > 1024 * 1024)
                return unavailable();
            if (!line.startsWith(']'))
                continue;
            const auto updates = QJsonDocument::fromJson(event).array();
            event.clear();
            route(updates, false);
        }
    }

    void route(const QJsonArray &updates, bool snapshot)
    {
        for (const auto &item : updates) {
            const auto object = item.toObject();
            if (metadata >= 0 && object["id"].toInt(-1) == metadata && object["info"].isNull()) {
                metadata = -1;
                select({});
            }
            if (object["props"].toObject().value("metadata.name") != "default")
                continue;
            metadata = object["id"].toInt(-1);
            const auto entries = object["metadata"].toArray();
            // pw-dump omits the removed key. Confirm the current default on
            // deletion without disturbing playback for unrelated stream keys.
            if (!snapshot && entries.isEmpty() && !target.isEmpty())
                confirm.start(150);
            for (const auto &entry : entries) {
                const auto property = entry.toObject();
                if (property["subject"].toInt(-1) == 0 && property["key"] == "default.audio.sink")
                    return select(property["value"].toObject().value("name").toString());
            }
        }
        if (snapshot)
            select({});
    }
};

Monitor::Monitor(Samples receive, Status report)
    : samples(std::move(receive)), status(std::move(report))
{
}
Monitor::~Monitor() = default;

bool Monitor::enabled() const
{
    return bool(impl);
}

bool Monitor::streaming() const
{
    return impl && impl->streaming();
}

void Monitor::setEnabled(bool enable)
{
    if (enabled() == enable)
        return;
    if (enable)
        impl = std::make_unique<Impl>(*this);
    else {
        impl.reset();
        samples({});
    }
}
} // namespace crosspoint
