// Private PipeWire fixture. Expose counts and channel peaks, never raw samples.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QThread>
#include <QVariantMap>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
import crosspoint.monitor;
import crosspoint.mixer;
import crosspoint.profiles;
import crosspoint.effects;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto root = QDir::homePath();
    QFile input;
    if (qEnvironmentVariable("PIPEWIRE_RUNTIME_DIR") != root ||
        qEnvironmentVariable("CROSSPOINT_PRIVATE_MONITOR") != root ||
        qEnvironmentVariable("PULSE_SERVER") != "unix:" + root + "/pulse/native" || !input.open(stdin, QIODevice::ReadOnly))
        return 1;

    qint64 frames = 0;
    int resets = 0, failures = 0, starts = 0;
    QString status;
    float peaks[2]{};
    QByteArray partial;
    auto values = crosspoint::factory()["values"].toMap();
    values["pattern"] = "audio";
    values["vizSmooth"] = false;
    crosspoint::Spectrum spectrum;
    crosspoint::Effects effects(crosspoint::lighting(values, crosspoint::keyPalette({}, {})));
    std::array<int, 9> most{};
    int lit = 0;
    crosspoint::Monitor monitor([&](const QByteArray &block) {
        if (QThread::currentThread() != app.thread())
            app.exit(2);
        const auto bands = spectrum.append(block);
        if (bands)
            effects.audio(*bands);
        if (block.isEmpty())
            effects.clearAudio();
        if (bands || block.isEmpty()) {
            const auto frame = effects.render(0);
            std::array<int, 9> cyan{};
            lit = 0;
            for (const auto &key : crosspoint::keyboard()) {
                const auto rgb = frame.value(key.zone);
                lit += rgb != QByteArray(3, 0);
                if (rgb == QByteArray::fromHex("00ffff"))
                    ++cyan[key.band];
            }
            for (size_t i = 0; i < cyan.size(); ++i)
                most[i] = std::max(most[i], cyan[i]);
        }
        if (block.isEmpty()) {
            ++resets;
            partial.clear();
            return;
        }
        partial.append(block);
        qsizetype i = 0;
        while (i + qsizetype(sizeof(peaks)) <= partial.size()) {
            float pair[2];
            std::memcpy(pair, partial.constData() + i, sizeof(pair));
            for (int c = 0; c < 2; ++c) {
                if (!std::isfinite(pair[c]))
                    app.exit(3);
                peaks[c] = std::max(peaks[c], std::abs(pair[c]));
            }
            ++frames;
            i += sizeof(pair);
        }
        partial.remove(0, i);
    }, [&](const QString &message) {
        if (QThread::currentThread() != app.thread())
            app.exit(4);
        status = message;
        if (status == "Following desktop output" && monitor.streaming())
            ++starts;
        if (status == "Waiting for PipeWire output")
            ++failures;
    });
    crosspoint::AudioCycle cycle;
    QSocketNotifier notifier(0, QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, [&] {
        const auto line = input.readLine();
        if (line.isEmpty())
            return app.quit();
        const auto command = line.trimmed();
        if (command == "output" || command == "input") {
            cycle.next(command == "input", [] { return true; }, [](const QString &error) {
                puts(QJsonDocument(QJsonObject{{"error", error}}).toJson(QJsonDocument::Compact).constData());
                fflush(stdout);
            });
            return;
        }
        if (command == "start" || command == "stop")
            monitor.setEnabled(command == "start");
        if (command == "reset") {
            peaks[0] = peaks[1] = 0;
            frames = 0;
            most = {};
        }
        QJsonArray columns;
        for (int count : most)
            columns.append(count);
        const QJsonObject report{{"enabled", monitor.enabled()}, {"streaming", monitor.streaming()}, {"status", status},
            {"frames", frames}, {"left", peaks[0]}, {"right", peaks[1]},
            {"lit", lit}, {"columns", columns},
            {"resets", resets}, {"failures", failures}, {"starts", starts}};
        puts(QJsonDocument(report).toJson(QJsonDocument::Compact).constData());
        fflush(stdout);
    });
    return app.exec();
}
