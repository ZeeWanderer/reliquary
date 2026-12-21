#include "desktopinstance.h"
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDir>
#include <QStandardPaths>
#include <QWindow>
#include <utility>

namespace {
const QString endpoint = "/org/tracker/Window";
}

DesktopInstance::Start DesktopInstance::start(const QString &directory, bool demo)
{
    // The bus can span graphical sessions. The catalogue path is deliberately
    // absent from the service name: a second --root goes to the same cabinet.
    auto display = qgetenv("WAYLAND_DISPLAY");
    if (display.isEmpty()) display = qgetenv("DISPLAY");
    const auto name = QString(demo ? "org.tracker.Demo.s" : "org.tracker.Cabinet.s") +
        QCryptographicHash::hash(display,QCryptographicHash::Sha256).toHex();
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (runtime.isEmpty()) return Start::Failed;
        fallback = std::make_unique<QLockFile>(QDir(runtime).filePath(name+".lock"));
        fallback->setStaleLockTime(0);
        if (fallback->tryLock()) return Start::Primary;
        qWarning("Tracker is already running or its runtime lock is unavailable. No session bus for activation.");
        return Start::Failed;
    }
    if (!bus.registerObject(endpoint,this,QDBusConnection::ExportScriptableSlots)) return Start::Failed;
    const reliquary::Activation target{name, endpoint, "org.tracker.Window",
                                      qEnvironmentVariable("XDG_ACTIVATION_TOKEN"), directory};
    const auto result = target.claim(4000);
    if (result == Start::Primary) service = name;
    if (result == Start::Failed) qWarning("Could not reach the existing Tracker window.");
    return result;
}

DesktopInstance::~DesktopInstance()
{
    if (service.isEmpty()) return;
    auto bus = QDBusConnection::sessionBus();
    bus.unregisterObject(endpoint);
    bus.unregisterService(service);
}

void DesktopInstance::attach(QWindow *target)
{
    window = target;
    if (pending) Activate(std::exchange(pendingToken,{}),std::exchange(pendingPath,{}));
}

void DesktopInstance::Activate(const QString &token,const QString &directory)
{
    if (!window) {
        pending = true;
        pendingToken = token;
        pendingPath = directory;
        return;
    }
    if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN",token.toUtf8());
    if (window->windowStates().testFlag(Qt::WindowMinimized))
        window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
    if (!window->isVisible()) window->show();
    if (window->handle() && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) window->raise();
    window->requestActivate();
    if (!token.isEmpty()) qunsetenv("XDG_ACTIVATION_TOKEN");
    if (directory.isEmpty() || QDir::isAbsolutePath(directory))
        QMetaObject::invokeMethod(window,"activatedFromDesktop",Q_ARG(QVariant,directory));
}
