module;
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>

module reliquary.activation;

namespace reliquary {
static QDBusMessage request(const Activation &target)
{
    auto message = QDBusMessage::createMethodCall(target.service, target.path, target.interface, "Activate");
    message.setAutoStartService(false);
    message << target.token << target.directory;
    return message;
}

Start Activation::claim(int timeoutMs) const
{
    const auto bus = QDBusConnection::sessionBus();
    // Claim atomically. Retry once if the owner exits before it can reply.
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto ownership = bus.interface()->registerService(service, QDBusConnectionInterface::DontQueueService);
        if (!ownership.isValid()) break;
        if (ownership.value() == QDBusConnectionInterface::ServiceRegistered) return Start::Primary;
        const auto reply = bus.call(request(*this), QDBus::Block, timeoutMs);
        if (reply.type() == QDBusMessage::ReplyMessage) return Start::Forwarded;
        const auto error = QDBusError(reply).type();
        if (error != QDBusError::ServiceUnknown && error != QDBusError::NoReply) break;
    }
    return Start::Failed;
}

void Activation::forward() const
{
    QDBusConnection::sessionBus().asyncCall(request(*this));
}
}
