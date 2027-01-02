// Private PipeWire fixture. Keep the synthetic take in memory and replay it
// through the same interface the editor uses.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
import crosspoint.micstream;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto root = QDir::homePath();
    QFile input;
    if (qEnvironmentVariable("CROSSPOINT_PRIVATE_MIC") != root ||
        qEnvironmentVariable("PIPEWIRE_RUNTIME_DIR") != root ||
        qEnvironmentVariable("PULSE_SERVER") != "unix:" + root + "/pulse/native" ||
        !input.open(stdin, QIODevice::ReadOnly))
        return 1;

    const QString receiver = "/devices/test/usb1/";
    QByteArray take;
    float peak = 0;
    int finished = 0;
    QString error;
    crosspoint::audio::MicStream stream([&](const QByteArray &samples) {
        if (QThread::currentThread() != app.thread() || samples.isEmpty() ||
            samples.size() % sizeof(float) || take.size() + samples.size() > 8 * 48000 * 4)
            return app.exit(2);
        for (qsizetype i = 0; i < samples.size(); i += sizeof(float)) {
            float value;
            std::memcpy(&value, samples.constData() + i, sizeof(value));
            if (!std::isfinite(value))
                return app.exit(3);
            peak = std::max(peak, std::abs(value));
        }
        take.append(samples);
    }, [&](const QString &message) {
        if (QThread::currentThread() != app.thread())
            return app.exit(4);
        ++finished;
        error = message;
    });
    QSocketNotifier notifier(0, QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, [&] {
        const auto line = input.readLine();
        if (line.isEmpty())
            return app.quit();
        const auto command = line.trimmed();
        if (command == "record" || command == "cancel") {
            take.clear();
            peak = 0;
            stream.record(receiver);
            if (command == "cancel")
                stream.stop();
        } else if (command == "chunks" || command == "play") {
            // Supply 20 or 50 ms at a time, including the final short block.
            const int frames = command == "chunks" ? 960 : 2400;
            stream.play(receiver, [&, frames, offset = qsizetype{}]() mutable {
                if (QThread::currentThread() != app.thread())
                    app.exit(6);
                const auto block = take.mid(offset, frames * sizeof(float));
                offset += block.size();
                return block;
            });
        } else if (command == "stop") {
            stream.stop();
        } else if (command != "state") {
            return app.exit(5);
        }
        const QJsonObject report{{"finished", finished}, {"error", error},
                                 {"frames", take.size() / 4}, {"peak", peak}};
        puts(QJsonDocument(report).toJson(QJsonDocument::Compact).constData());
        fflush(stdout);
    });
    return app.exec();
}
