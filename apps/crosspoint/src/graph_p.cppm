module;
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStringList>
#include <QVariantMap>
#include <cmath>
#include <algorithm>

module crosspoint.playback:graph_p;
import crosspoint.acoustics;

namespace crosspoint::audio
{
using Controls = QMap<QString, double>;
namespace
{
double level(const QVariantMap &profile, const QString &key, int low, int high)
{
    bool ok;
    const int value = profile.value(key).toInt(&ok);
    if (!ok || value < low || value > high)
        throw QStringLiteral("Invalid headphone setting. Reset the affected field.");
    return value;
}
} // namespace

Controls controls(const QVariantMap &profile, bool bypass, bool stereo)
{
    Controls values;
    const QString field = stereo ? "stereoStage" : "surroundRoom";
    const auto stage = profile.value(field).toString();
    if (!bypass && !validStage(field, stage))
        throw QStringLiteral("Invalid listening mode. Reset it under Listen.");
    const bool spatial = !bypass && profile.value("spatial").toBool() && stage != "off";
    const bool wide = spatial && stage == "wide";
    // A single damped, crossed reflection suggests the size of the room.
    // Keep the directional path undelayed and normalize the combined gain.
    const double delay = stage == "sports" ? .033 : stage == "entertainment" ? .013 : .006;
    const double reflection = !spatial ? 0. : stage == "sports" ? .26 :
                              stage == "entertainment" ? .18 : stage == "traditional" ? .12 : 0.;
    for (const auto channel : channels) {
        const auto key = QString("trim") + channel;
        values[key + ":Gain 1"] = bypass ? 1. : level(profile, key, 0, 100) / 100.;
    }
    for (const QString ear : {"L", "R"}) {
        // Wide uses the existing +/-90 degree responses instead of the
        // front pair. Keep channel trims ahead of the virtual speakers.
        values["side" + ear + ":Gain 1"] = wide ? 0 : 1;
        values["side" + ear + ":Gain 2"] = wide ? 1 : 0;
        values["wet" + ear + ":Gain 1"] = wide ? 0 : 1;
        values["wet" + ear + ":Gain 2"] = wide ? 0 : 1;
        values["wet" + ear + ":Gain 7"] = wide ? 1 : .7071;
        values["wet" + ear + ":Gain 8"] = wide ? 1 : .7071;
        values["bounce" + ear + ":Delay (s)"] = reflection ? delay : .006;
        values["stage" + ear + ":Gain 1"] = 1. / (1. + reflection);
        values["stage" + ear + ":Gain 2"] = reflection / (1. + reflection);
        double highest = 0;
        for (int hz : bands) {
            const auto key = "eq" + QString::number(hz);
            const double gain = bypass ? 0. : level(profile, key, -12, 12);
            values[key + ear + ":Gain"] = gain;
            highest = std::max(gain, highest);
        }
        // Leave room for the surround fold-down. Compensate upward EQ
        // adjustments in both ears to preserve the stereo image.
        const double headroom = .60 * std::pow(10., -highest / 20);
        values["mode" + ear + ":Gain 1"] = spatial ? 0 : headroom;
        values["mode" + ear + ":Gain 2"] = spatial ? headroom : 0;
    }
    return values;
}

QByteArray configuration(qint64 serial, const QString &name, const QString &session, const Controls &values,
                         const QJsonObject &filters)
{
    QJsonArray nodes, links, inputs, outputs, positions;
    const auto add = [&](const QString &id, const QString &type, QJsonObject control = {}, QJsonObject config = {}) {
        const auto prefix = id + ":";
        for (auto it = values.cbegin(); it != values.cend(); ++it)
            if (it.key().startsWith(prefix))
                control.insert(it.key().sliced(prefix.size()), it.value());
        QJsonObject node{{"type", "builtin"}, {"name", id}, {"label", type}};
        if (!control.isEmpty()) node.insert("control", control);
        if (!config.isEmpty()) node.insert("config", config);
        nodes.append(node);
    };
    const auto link = [&](const QString &source, const QString &sink, int port = 0) {
        const auto suffix = port ? " " + QString::number(port) : QString{};
        links.append(QJsonObject{{"output", source + ":Out"}, {"input", sink + ":In" + suffix}});
    };

    // Match the impulse energy to the conventional stereo coefficients.
    // Low frequencies have a single centered feed in both modes.
    constexpr double downmix[2][8]{{1, 0, .7071, .35, .7071, 0, .7071, 0},
                                   {0, 1, .7071, .35, 0, .7071, 0, .7071}};
    for (int i = 0; i < int(channels.size()); ++i) {
        const QString ch = channels[i];
        positions.append(ch);
        inputs.append("trim" + ch + ":In 1");
        add("trim" + ch, "mixer");
        if (ch == "LFE") {
            add("bass", "bq_lowpass", {{"Freq", 120.}, {"Q", .707}});
            link("trimLFE", "bass");
        } else {
            auto speaker = "trim" + ch;
            if (ch == "SL" || ch == "SR") {
                speaker = "side" + ch.right(1);
                add(speaker, "mixer");
                link("trim" + ch, speaker, 1);
                link("trimF" + ch.right(1), speaker, 2);
            }
            for (int ear = 0; ear < 2; ++ear) {
                const auto filter = ch + (ear ? "R" : "L");
                const auto samples = filters.value(filter).toString();
                if (!samples.startsWith("/ir:48000,"))
                    throw QStringLiteral("The headphone renderer returned incomplete filters.");
                add(filter, "convolver", {}, {{"filename", samples}, {"blocksize", 64}});
                link(speaker, filter);
            }
        }
    }
    for (int side = 0; side < 2; ++side) {
        const QString ear = side ? "R" : "L";
        QJsonObject dry, wet;
        for (int i = 0; i < int(channels.size()); ++i) {
            const QString ch = channels[i];
            const auto gain = "Gain " + QString::number(i + 1);
            dry[gain] = downmix[side][i];
            wet[gain] = ch == "LFE" ? .35 : (i > 3 ? .7071 : 1.);
            link(ch == "LFE" ? "bass" : "trim" + ch, "dry" + ear, i + 1);
            link(ch == "LFE" ? "bass" : ch + ear, "wet" + ear, i + 1);
        }
        add("dry" + ear, "mixer", dry);
        add("wet" + ear, "mixer", wet);
        add("wall" + ear, "bq_lowpass", {{"Freq", 5500.}, {"Q", .707}});
        add("bounce" + ear, "delay", {}, {{"max-delay", .04}});
        add("stage" + ear, "mixer");
        link("wet" + ear, "wall" + ear);
        link("wall" + ear, "bounce" + ear);
        link("wet" + ear, "stage" + ear, 1);
        link(side ? "bounceL" : "bounceR", "stage" + ear, 2);
        QString previous = "mode" + ear;
        add(previous, "mixer");
        link("dry" + ear, previous, 1);
        link("stage" + ear, previous, 2);
        for (int hz : bands) {
            const auto band = "eq" + QString::number(hz) + ear;
            add(band, "bq_peaking", {{"Freq", hz}, {"Q", 1.}});
            link(previous, band);
            previous = band;
        }
        outputs.append(previous + ":Out");
    }
    const QJsonObject graph{{"nodes", nodes}, {"links", links}, {"inputs", inputs}, {"outputs", outputs}};
    const QJsonObject capture{{"node.name", name}, {"crosspoint.route", session},
                              {"media.class", "Audio/Sink"}, {"priority.session", 1},
                              {"node.virtual", true}, {"audio.channels", 8}, {"audio.position", positions}};
    // An object serial cannot be reused by a replacement node on this server.
    // On unplug, retain a silent sink so games cannot fall back to speakers.
    const QJsonObject playback{{"node.name", name + ".output"}, {"crosspoint.route", session},
                               {"target.object", QString::number(serial)},
                               {"node.passive", true}, {"node.dont-move", true}, {"node.dont-fallback", true},
                               {"node.linger", true}, {"stream.dont-remix", true},
                               {"audio.channels", 2}, {"audio.position", QJsonArray{"FL", "FR"}}};
    const auto label = "Crosspoint 7.1 - " + name.right(4);
    const QJsonObject args{{"node.description", label}, {"media.name", label}, {"audio.rate", rate},
                           {"filter.graph", graph}, {"capture.props", capture}, {"playback.props", playback}};
    return R"pw(context.spa-libs = {
    audio.convert.* = audioconvert/libspa-audioconvert
    support.* = support/libspa-support
}
context.modules = [
    { name = libpipewire-module-rt flags = [ ifexists nofail ] }
    { name = libpipewire-module-protocol-native }
    { name = libpipewire-module-client-node }
    { name = libpipewire-module-adapter }
    { name = libpipewire-module-filter-chain args = )pw" +
        QJsonDocument(args).toJson(QJsonDocument::Compact) + " }\n]\n";
}
}
