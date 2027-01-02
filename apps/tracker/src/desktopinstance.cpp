#include "desktopinstance.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QWindow>
#include <sys/stat.h>
#include <utility>
#include <stop_token>
import reliquary.jobs;

namespace {
const QString endpoint = "/org/tracker/Window";

// Publication atomically replaces the file while the running cabinet keeps
// its embedded QML. Check only on reactivation, without watching the build.
bool executableReplaced()
{
    const auto path = QFile::encodeName(QCoreApplication::applicationFilePath());
    struct stat running{}, installed{};
    return ::stat("/proc/self/exe",&running)==0 && ::stat(path.constData(),&installed)==0 &&
           (running.st_dev!=installed.st_dev || running.st_ino!=installed.st_ino);
}
}

std::function<DesktopInstance::Start()> DesktopInstance::prepare(const QString &directory, bool demo)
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
        if (runtime.isEmpty()) return {};
        fallback = std::make_shared<QLockFile>(QDir(runtime).filePath(name+".lock"));
        fallback->setStaleLockTime(0);
        return [lease=fallback] {
            if (lease->tryLock()) return Start::Primary;
            qWarning("Tracker is already running or its runtime lock is unavailable. No session bus for activation.");
            return Start::Failed;
        };
    }
    if (!bus.registerObject(endpoint,this,QDBusConnection::ExportScriptableSlots)) return {};
    const reliquary::Activation target{name, endpoint, "org.tracker.Window",
                                      qEnvironmentVariable("XDG_ACTIVATION_TOKEN"), directory};
    service=name;
    return [target] {
        const auto result=target.claim(4000);
        if (result==Start::Failed) qWarning("Could not reach the existing Tracker window.");
        return result;
    };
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
    reliquary::activateWindow(window, token);
    if (!directory.isEmpty()) {
        if (QDir::isAbsolutePath(directory))
            QMetaObject::invokeMethod(window,"activatedFromDesktop",Q_ARG(QVariant,directory),Q_ARG(QVariant,false));
        return;
    }
    using namespace reliquary::jobs;
    submit(this,"tracker.activation",Lane::Io,Priority::Idle,[this](std::stop_token) -> Delivery {
        if (!executableReplaced()) return {};
        return [this] {
            if (window) QMetaObject::invokeMethod(window,"activatedFromDesktop",
                                                   Q_ARG(QVariant,QString{}),Q_ARG(QVariant,true));
        };
    });
}
