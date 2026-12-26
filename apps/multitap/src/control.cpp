#include "panel.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
import multitap.control;

namespace
{
QString encode(const QJsonObject &result)
{
    return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
}

QString failure(const QString &error)
{
    return encode({{"ok", false}, {"error", error}});
}
}

QString Panel::controlStatus() const
{
    QJsonArray players;
    for (const auto &value : state.value("players").toList()) {
        const auto seat = value.toMap();
        QJsonObject player{{"ref", generation + seat.value("token").toString()}};
        for (const auto key : {"pending", "mask", "requested", "unknown", "awaiting"})
            player.insert(key, QJsonValue::fromVariant(seat.value(key)));
        players.append(player);
    }
    QJsonObject result{{"ok", true}, {"pid", QCoreApplication::applicationPid()}, {"demo", sample},
                       {"waiting", state.contains("waiting")}, {"players", players}};
    for (const auto key : {"connected", "ready", "closed", "desktop", "reserved", "steamPanel", "sessions"})
        result.insert(key, state.value(key).toBool());
    for (const auto key : {"game", "devices", "apiIssues", "reason", "gamepad"})
        if (state.contains(key)) result.insert(key, QJsonValue::fromVariant(state.value(key)));
    return encode(result);
}

QString Panel::Control(const QStringList &words, bool demo, const QDBusMessage &call)
{
    if (demo != sample)
        return failure(sample ? "The running window is a demo. Use --demo." : "A live window is already running.");
    if (const auto error = multitap::control::validate(words, demo); !error.isEmpty()) return failure(error);
    const auto action = words.first();
    if (action == "status") return controlStatus();
    if (action == "show") {
        Activate({}, {});
        return controlStatus();
    }
    if (action == "retry") {
        retry();
        return controlStatus();
    }
    if (!requests.isEmpty()) return failure("Another command is pending. Check status.");
    if (action == "quit") {
        if (state.value("reserved").toBool() || !state.value("players").toList().isEmpty())
            return failure("End the session before quitting.");
        QTimer::singleShot(0, this, [this] { if (window) window->close(); });
        return controlStatus();
    }
    if (!state.value("connected").toBool() || helper.state() != QProcess::Running)
        return failure("The helper is not connected.");
    const auto id = QUuid::createUuid().toString(QUuid::Id128);
    QVariantMap request{{"action", action}, {"request", id}, {"game", state.value("game")}, {"desktop", state.value("desktop")}};
    if (action == "share") {
        request.insert("enabled", words.at(1) == "on");
    } else if (action == "invite") {
        request.insert("target", QString::number(words.at(1).toUInt()));
    } else if (words.size() > 1) {
        if (!words.at(1).startsWith(generation)) return failure("Expired guest reference.");
        request.insert("target", words.at(1).mid(generation.size()));
    }
    if (action == "pad") {
        request.insert("control", words.at(2));
        request.insert("enabled", words.at(3) == "on");
        if (words.size() == 5) {
            request.insert("x", words.at(3).toDouble());
            request.insert("y", words.at(4).toDouble());
        }
    }
    if (action == "input") {
        const QStringList devices{"gamepad", "keyboard", "mouse"};
        request.insert("device", devices.indexOf(words.at(2)));
        request.insert("enabled", words.at(3) == "on");
    }
    call.setDelayedReply(true);
    requests.insert(id, call);
    QTimer::singleShot(4500, this, [this, id] {
        completeControl(id, "No acknowledgement from the helper. Check status before retrying.");
    });
    command(request);
    return {};
}

void Panel::completeControl(const QString &id, const QString &error)
{
    if (!requests.contains(id)) return;
    const auto call = requests.take(id);
    const auto result = error.isEmpty() ? controlStatus() : failure(error);
    QDBusConnection::sessionBus().send(call.createReply(QVariant(result)));
}

void Panel::resetControl()
{
    generation = QUuid::createUuid().toString(QUuid::Id128).left(12) + "-";
    for (const auto &id : requests.keys()) completeControl(id, "Steam connection changed. Check status.");
}
