#include "controller.h"
#include "session.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <optional>
#include <stop_token>
import crosspoint.profiles;
import reliquary.jobs;

// A filesystem event alone cannot retarget an existing application. Only
// our own session executable can acknowledge a match save, and the helper
// accepts requests only from its parent while that writer holds the lease.
bool Controller::MatchesSaved(const QString &profile, const QString &revision)
{
    if (!calledFromDBus() || !editor.isEmpty() || profile.isEmpty() || profile.size() > 80 ||
        revision.size() != 64)
        return false;
    const auto request = message();
    const auto bus = connection();
    setDelayedReply(true);
    const auto finish = [request, bus](bool applied) { bus.send(request.createReply(applied)); };
    auto query = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                "org.freedesktop.DBus", "GetConnectionUnixProcessID");
    query << request.service();
    auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(query, 500), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, finish, profile, revision](auto *call) {
        const QDBusPendingReply<uint> pid = *call;
        call->deleteLater();
        if (pid.isError() || !editor.isEmpty()) return finish(false);
        const auto read = [this, profile, revision, finish, process=pid.value(), dir=directory](std::stop_token) {
            std::optional<QJsonObject> saved;
            if (QFileInfo(QString("/proc/%1/exe").arg(process)).canonicalFilePath() ==
                QCoreApplication::applicationFilePath()) {
                saved = crosspoint::readIndex(dir);
                if (saved && QCryptographicHash::hash(QJsonDocument(*saved).toJson(QJsonDocument::Compact),
                                                      QCryptographicHash::Sha256).toHex() != revision.toLatin1())
                    saved.reset();
            }
            return [this, finish, profile, saved] { finish(saved && acceptMatches(*saved, profile)); };
        };
        using namespace reliquary::jobs;
        if (!submit(this, "crosspoint.matches", Lane::Io, Priority::Control, read, {.resource="crosspoint.index"}))
            finish(false);
    });
    return false;
}
