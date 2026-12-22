module;
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QGuiApplication>
#include <QWindow>

module reliquary.activation;

namespace reliquary {
void activateWindow(QWindow *window, const QString &token)
{
    if (!window) return;
    // Qt consumes the one-shot grant on show or requestActivate. Never
    // leave a forwarded token available to later windows or child processes.
    if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
    if (window->windowStates().testFlag(Qt::WindowMinimized))
        window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
    if (!window->isVisible()) window->show();
    if (window->handle() && QGuiApplication::platformName() == "xcb") window->raise();
    window->requestActivate();
    if (!token.isEmpty()) qunsetenv("XDG_ACTIVATION_TOKEN");
}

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
