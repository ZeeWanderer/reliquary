#include "desk.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QSysInfo>
#include <QVersionNumber>
#include <chrono>

import crosspoint.hardware;
import crosspoint.profiles;
import crosspoint.gamestate;

QVariantMap Desk::diagnosticSnapshot() const
{
    using namespace std::chrono;
    const qint64 tick = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    static const auto runtime = [] {
        const auto platform = QGuiApplication::platformName();
        const auto kernel = QVersionNumber::fromString(QSysInfo::kernelVersion());
        return QString("Crosspoint  ·  Linux %1  ·  Qt %2  ·  %3")
            .arg(kernel.toString(), QString::fromLatin1(qVersion()),
                 platform.startsWith("wayland") ? "Wayland" : platform == "xcb" ? "X11" : "Other");
    }();
    // Only use fixed labels and version numbers. A raw object can contain
    // local names, device identifiers, input bindings or paths in errors.
    QStringList rows{runtime};
    const auto route = serviceStopped ? "offline" : activePinned() ? "pinned" : !following() ? "manual" :
                       listening() ? "following games" : "waiting for KWin";
    rows << QString("Session  ·  %1  ·  %2  ·  %3")
        .arg(sample ? "sample devices" : connected ? "owner connected" : "owner unavailable",
             tray ? "tray available" : "no tray", route);
    const bool sdk = !state.value("ledGames").toObject().isEmpty();
    const auto links = gameLinks();
    if (!sample && (!links.isEmpty() || sdk)) {
        const auto access = gameLighting();
        const auto phase = [&](const QString &key, bool linked) {
            if (!linked) return "unlinked";
            if (links.contains(key) && !links.value(key).toBool()) return "invalid";
            if (!access.value(key).toBool()) return "denied";
            if (!access.value("enabled").toBool()) return "paused";
            if (!connected) return "unknown";
            if (output.value("gameSource") != key) return "inactive";
            return output.value("gameReceiving").toBool() ? "receiving" : "no updates";
        };
        QStringList details{"Game lighting"};
        for (const auto &source : crosspoint::game::catalog().all())
            details << source.shortName + " " + phase(source.appId(), links.contains(source.appId()));
        details << QStringLiteral("LED SDK ") + (sdk && !access.value("sdk").toBool() ? "paused" : phase("sdk", sdk));
        rows << details.join("  ·  ");
    }
    using crosspoint::hardware::Kind;
    const auto grants = crosspoint::keyboardSettings(state);
    int number = 0;
    for (const auto &item : units) {
        const auto device = item.toMap();
        const auto id = device.value("uid").toString();
        const auto info = crosspoint::hardware::traits(device);
        const auto link = device.value("link").toString();
        const auto flag = [&](const char *key) { return output.value(id + key).toBool(); };
        const auto name = info.kind == Kind::Keyboard ? "Keyboard" : info.kind == Kind::Mouse ? "Mouse" :
                          info.kind == Kind::Headset ? "Headset" : "Device";
        const auto label = QString("%1 %2").arg(name).arg(++number);
        const auto transport = link == "LIGHTSPEED" || link == "USB" || link == "USB receiver" ? link :
                               info.cable() ? QStringLiteral("USB") : info.radio() ? QStringLiteral("Wireless") :
                               info.receiver() ? QStringLiteral("Receiver") : QStringLiteral("unknown connection");
        const auto observed = device.value("presence").toString();
        const auto presence = observed == "saved" ? "saved only" :
            observed == "detached" ? "disconnected" : observed == "receiverOnly" ? "headset offline" :
            observed == "receiver" ? "headset state unknown" : !device.value("online").toBool() ? "offline" :
            !info.receiver() && !device.value("identified").toBool() ? "unidentified" : "online";
        rows << QString("%1  ·  %2  ·  %3").arg(label, transport, presence);
        if (sample)
            continue;
        if (info.kind == Kind::Keyboard) {
            const auto access = grants.value(id) ? "lighting and typing" : grants.contains(id) ? "lighting" : "none";
            rows << QString("%1  ·  Saved access  ·  %2").arg(label, access);
            if (!connected)
                continue;
            const auto status = crosspoint::observedLighting(output, id, flag("/typing"));
            const bool live = flag("/saved");
            const auto lighting = live ? status.value("lighting").toString() : QStringLiteral("off");
            const auto listener = live && status.value("listening").toBool() ? "active" : "stopped";
            rows << QString("%1  ·  Lighting %2  ·  Typing %3  ·  Listener %4")
                .arg(label, lighting, live ? status.value("effect", "unknown").toString() : "off", listener);
            if (live && status.contains("reason"))
                rows << QString("%1  ·  Lighting diagnostic  ·  %2").arg(label, status.value("reason").toString());
        } else if (connected && (info.services.sensitivity || info.services.audio)) {
            const auto phase = flag("/busy") ? "applying" : flag("/error") ? "error" :
                               flag("/enabled") ? "active" : "off";
            if (info.services.sensitivity)
                rows << QString("%1  ·  DPI control %2  ·  Software buttons %3")
                    .arg(label, phase, flag("/software") ? "on" : "off");
            else
                rows << QString("%1  ·  Playback %2  ·  Surround %3  ·  Voice %4")
                    .arg(label, phase, flag("/surroundActive") ? "on" : "off",
                         flag("/voiceError") ? "error" : flag("/voiceInUse") ? "in use" :
                         output.value("voiceOwner") == id ? "enabled" : "off");
        }
    }
    if (!number)
        rows << "No devices";
    return {{"lines", rows}, {"tick", tick}};
}

bool Desk::copyReport(const QStringList &lines) const
{
    auto *clipboard = QGuiApplication::clipboard();
    if (!clipboard || lines.isEmpty())
        return false;
    clipboard->setText(lines.join('\n'));
    return true;
}
