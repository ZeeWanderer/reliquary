// The test owns an isolated PipeWire session. Substitute only the USB lookup.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <QVariantMap>
#include <cstdio>
#include <memory>
#include <string>
import crosspoint.mixer;
import crosspoint.profiles;
import crosspoint.voice;
import crosspoint.voiceroute;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto serial = qEnvironmentVariableIntValue("CROSSPOINT_TEST_RECEIVER");
    if (argc != 2 || serial < 1 || qEnvironmentVariable("PIPEWIRE_RUNTIME_DIR") != QDir::homePath() ||
        qEnvironmentVariable("CROSSPOINT_PRIVATE_VOICE") != QDir::homePath() ||
        qEnvironmentVariable("PULSE_SERVER") != "unix:" + QDir::homePath() + "/pulse/native")
        return 1;
    const auto plugin = QString::fromLocal8Bit(argv[1]);
    const QString unit(24, 'c');
    QTemporaryDir tmp;
    const auto share = [&](bool locked) {
        QJsonObject locks;
        if (locked)
            locks[unit + "/voice"] = "Game";
        return crosspoint::saveIndex(tmp.path(), {{"games", QJsonObject{{"Game", "123"}}}, {"locks", locks}});
    };
    QFile in;
    if (!tmp.isValid() || !share(false) || !in.open(stdin, QIODevice::ReadOnly))
        return 2;
    const auto send = [](const QVariantMap &data) {
        puts(QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact).constData());
        fflush(stdout);
    };
    QStringList stages;
    const auto observe = [&](const QVariantMap &data) {
        stages = data.value("voiceStages").toStringList();
        if (!data.value("activityOnly").toBool()) send(data);
    };
    auto route = std::make_unique<crosspoint::audio::VoiceRoute>(unit, plugin, observe, [serial] {
        QFile current(QDir::home().filePath("receiver"));
        if (current.open(QIODevice::ReadOnly))
            return crosspoint::HeadsetSink{"alsa_input.receiver", current.readAll().trimmed().toLongLong()};
        return crosspoint::HeadsetSink{"alsa_input.receiver", serial};
    });
    crosspoint::AudioCycle cycle;
    QSocketNotifier input(0, QSocketNotifier::Read);
    QObject::connect(&input, &QSocketNotifier::activated, [&] {
        const auto line = in.readLine();
        if (line.isEmpty()) {
            app.quit();
            return;
        }
        const auto request = QJsonDocument::fromJson(line).object();
        if (request.contains("activity")) {
            send({{"voiceStages", stages}});
            return;
        }
        if (request.contains("stop")) {
            route.reset();
            send({{"stopped", true}});
            return;
        }
        if (request.contains("cycle")) {
            cycle.next(true, [] { return true; }, [&](QString error) { send({{"error", error}}); });
            return;
        }
        const QString profile = request.value("profile").toString("Desktop");
        QJsonObject edits;
        if (request.value("all").toBool()) {
            // A large profile change exercises every control, including
            // Bypass. The listener must hear a dry signal on the same node.
            for (const auto &field : crosspoint::voice::controls()) {
                const auto key = unit + "/" + QString::fromStdString(field.name);
                edits[key] = field.toggle() ? QJsonValue(true)
                                            : QJsonValue(field.low == field.initial ? field.high : field.low);
            }
        } else if (request.contains("delay")) {
            edits[unit + "/voiceFxDelay"] = true;
            edits[unit + "/voiceFxDelayLeft"] = request.value("delay");
            edits[unit + "/voiceFxDelayRight"] = request.value("delay");
            edits[unit + "/voiceFxDelayMix"] = 100;
            edits[unit + "/voiceFxDelayFeedback"] = 0;
        } else if (request.contains("level")) {
            edits[unit + "/voiceOutput"] = true;
            edits[unit + "/voiceOutputLevel"] = request.value("level");
        }
        if (!edits.isEmpty() && !crosspoint::writeOverrides(tmp.path(), profile, edits))
            return app.exit(3);
        if (request.contains("share") && !share(request.value("share").toBool()))
            return app.exit(4);
        const crosspoint::ProfileSnapshot inputs(tmp.path(), profile, crosspoint::readIndex(tmp.path()).value_or(QJsonObject{}));
        route->apply(inputs);
    });
    return app.exec();
}
