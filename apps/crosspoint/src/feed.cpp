module;
#include <QDateTime>
#include <QByteArray>
#include <QMap>
#include <variant>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <functional>
#include <memory>
#include <stdexcept>

module crosspoint.feed;
import crosspoint.gamestate;
import reliquary.sibling;

namespace crosspoint::game
{
Feed::Feed(std::function<void()> notify, quint16 port) : changed(std::move(notify)), sdkPort(port)
{
    expiry.setSingleShot(true);
    expiry.setTimerType(Qt::PreciseTimer);
    QObject::connect(&expiry, &QTimer::timeout, [this] {
        current = {};
        // A delayed retry can still fall inside the timestamp tolerance.
        // Treat expiry as a fresh start even though the port stays open.
        latest = QDateTime::currentSecsSinceEpoch();
        changed();
    });
}

QString Feed::openSdk()
{
    using Listen = QObject *(*)(quint16, const std::function<void(const SdkLights &)> &,
                                std::function<void(bool)> &, QByteArray &);
    try {
        const auto listen = reinterpret_cast<Listen>(reliquary::sibling(CROSSPOINT_LED, "crosspointLedV2"));
        sdkServer.reset(listen(sdkPort, [this](const SdkLights &state) {
            if (!registration.contains("sdk"))
                return;
            const auto *last = std::get_if<SdkLights>(&current);
            if (last && *last == state)
                return;
            current = state;
            changed();
        }, focus, resume));
        if (!sdkServer)
            return QStringLiteral("LED SDK port %1 busy. Close the other listener and refocus the game.").arg(sdkPort);
    } catch (const std::runtime_error &) {
        return QStringLiteral("Game listener missing. Reinstall Crosspoint.");
    }
    return {};
}

void Feed::select(const QJsonObject &link, bool keyboardLive, bool unlocked, int reloadLimit)
{
    reloadThreshold = reloadLimit;
    const auto *source = keyboardLive ? registeredSource(link) : nullptr;
    const bool native = source != nullptr;
    const bool paused = keyboardLive && link.value("sdkPaused").toBool();
    const bool listening = keyboardLive && !paused &&
        (!link.value("sdk").toString().isEmpty() || link.value("sdkStandby").toBool());
    auto owner = link;
    if (native) {
        // Grant changes must not reset a continuing match or its expiry.
        owner.remove("sdkStandby");
        owner.remove("sdkPaused");
        owner.remove("sdk");
    }
    const bool same = unlocked && (native || listening) && registration == owner && (native ? nativeServer : sdkServer);
    if (!same) {
        nativeServer.reset();
        expiry.stop();
        latest = 0;
        current = {};
        registration = {};
    }
    // Keep registration across focus changes. A screen lock closes both
    // sockets but the runtime reconnects with a batch for its old instance.
    // A native listener has priority if the ports happen to coincide.
    const bool allowSdk = listening && unlocked && !(native && link.value("port").toInt() == sdkPort);
    if (!allowSdk) {
        focus = {};
        sdkServer.reset();
    }
    // A paused runtime may resume with its previous binding. Dropping the
    // last grant or keyboard invalidates it even if the socket is closed.
    if (!listening && !paused)
        resume.clear();
    failure.clear();
    if (!native && !listening) {
        selected.clear();
        return;
    }
    selected = native ? source->appId() : QStringLiteral("sdk");
    if (!unlocked) {
        failure = "Waiting for unlocked Plasma";
        return;
    }
    registration = owner;
    if (allowSdk && !sdkServer) {
        const auto error = openSdk();
        if (!native)
            failure = error;
    }
    if (same)
        return;
    if (focus)
        focus(registration.contains("sdk"));
    if (!native) {
        title = QStringLiteral("LED SDK");
        return;
    }
    title = source->shortName;
    // The game can retry a snapshot from before lock, a focus change or
    // keyboard loss. Only accept reports from this listener's lifetime.
    // Provider timestamps have whole-second precision.
    latest = QDateTime::currentSecsSinceEpoch();
    using Open = QObject *(*)(quint16, const std::function<bool(const QJsonObject &)> &);
    try {
        const auto open = reinterpret_cast<Open>(reliquary::sibling(CROSSPOINT_FEED, "crosspointFeedV1"));
        nativeServer.reset(open(quint16(link.value("port").toInt()), [this, appId=source->id](const QJsonObject &report) {
            auto state = parse(appId, report, registration.value("token").toString(),
                               QDateTime::currentSecsSinceEpoch(), latest, current, reloadThreshold);
            if (!state)
                return false;
            expiry.start(5000);
            if (*state != current) {
                current = *state;
                changed();
            }
            return true;
        }));
        if (!nativeServer)
            failure = "Local port busy. Disconnect and reconnect " + title + ".";
    } catch (const std::runtime_error &) {
        failure = "Game listener missing. Reinstall Crosspoint.";
    }
}

QString Feed::status() const
{
    if (!failure.isEmpty())
        return failure;
    if (selected.isEmpty())
        return {};
    if (registration.value("sdkStandby").toBool())
        return "LED SDK ready. Focus the permitted game.";
    return connected(current) ? "Receiving " + title + " lighting" : "Waiting for " + title + " updates";
}
} // namespace crosspoint::game
