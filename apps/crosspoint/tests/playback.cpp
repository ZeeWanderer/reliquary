// Isolated PipeWire fixture. Only the physical USB lookup is substituted.
#include "audition.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <cstdio>
import crosspoint.playback;
import crosspoint.profiles;
import reliquary.jobs;

int main(int argc, char **argv)
{
    if (argc == 2 && QByteArrayView(argv[1]) == "--session-filters") {
        if (QFile::exists(qEnvironmentVariable("CROSSPOINT_PRIVATE_PLAYBACK") + "/partial-filters")) {
            puts(R"({"FLL":"/ir:48000,0.2"})");
            return 0;
        }
        return crosspoint::audio::writeHeadphoneFilters();
    }
    QCoreApplication app(argc, argv);
    const auto serial = qEnvironmentVariableIntValue("CROSSPOINT_TEST_RECEIVER");
    if (serial < 1 || qEnvironmentVariable("PIPEWIRE_RUNTIME_DIR") != QDir::homePath() ||
        qEnvironmentVariable("CROSSPOINT_PRIVATE_PLAYBACK") != QDir::homePath() ||
        qEnvironmentVariable("PULSE_SERVER") != "unix:" + QDir::homePath() + "/pulse/native")
        return 1;
    QTemporaryDir tmp;
    if (!tmp.isValid() || !crosspoint::saveIndex(tmp.path(), {}))
        return 2;
    const QString unit(24, 'b');
    QFile in;
    if (!in.open(stdin, QIODevice::ReadOnly))
        return 3;
    QSocketNotifier input(0, QSocketNotifier::Read);
    reliquary::jobs::DrainOnExit drain;
    Audition audition(nullptr);
    std::unique_ptr<crosspoint::audio::Playback> bus;
    const auto send = [](const QVariantMap &data) {
        puts(QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact).constData());
        fflush(stdout);
    };
    QStringList modes;
    const auto observe = [&](const QVariantMap &data) {
        const auto mode = data.value("listeningMode").toString();
        if (!mode.isEmpty()) modes.append(mode);
        if (!data.value("activityOnly").toBool()) send(data);
    };
    QObject::connect(&audition, &Audition::failed, [&](const QString &error) {
        send({{"error", true}, {"status", error}});
    });
    QObject::connect(&input, &QSocketNotifier::activated, [&] {
        const auto line = in.readLine();
        if (line.isEmpty()) {
            app.quit();
            return;
        }
        const auto request = QJsonDocument::fromJson(line).object();
        if (request.contains("observed")) {
            send({{"modes", modes}});
            modes.clear();
            return;
        }
        if (request.contains("testTone")) {
            const QString error = audition.play(0, 40, request.value("testTone").toInteger());
            send({{"error", !error.isEmpty()}, {"status", error}});
            return;
        }
        if (request.contains("stop")) {
            audition.close();
            bus.reset();
            send({{"stopped", true}});
            return;
        }
        if (!bus)
            bus = std::make_unique<crosspoint::audio::Playback>(unit, observe, [serial] {
                QFile current(QDir::home().filePath("receiver"));
                if (current.open(QIODevice::ReadOnly))
                    return crosspoint::HeadsetSink{"test_headphones", current.readAll().trimmed().toLongLong()};
                return crosspoint::HeadsetSink{"test_headphones", serial};
            });
        const QString profile = request.value("profile").toString("Desktop");
        const auto settings = request.value("values").toObject();
        if (request.contains("values")) {
            QJsonObject edits;
            for (auto it = settings.begin(); it != settings.end(); ++it)
                edits[unit + "/" + it.key()] = it.value();
            if (!crosspoint::writeOverrides(tmp.path(), profile, edits))
                app.exit(3);
        }
        if (request.contains("share")) {
            QJsonObject locks;
            if (request.value("share").toBool())
                locks[unit + "/surround"] = "Game";
            if (!crosspoint::saveIndex(tmp.path(), {{"games", QJsonObject{{"Game", "123"}}}, {"locks", locks}}))
                app.exit(4);
        }
        const crosspoint::ProfileSnapshot inputs(tmp.path(), profile, crosspoint::readIndex(tmp.path()).value_or(QJsonObject{}));
        if (request.contains("bypass"))
            bus->apply(inputs, request.value("bypass").toBool());
        bus->apply(inputs);
    });
    return app.exec();
}
