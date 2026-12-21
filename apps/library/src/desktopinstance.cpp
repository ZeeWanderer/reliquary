#include "desktopinstance.h"
#include "shelf.h"

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QtConcurrent/QtConcurrentRun>
#include <QWindow>
#ifdef Q_OS_LINUX
#include <QtGui/qpa/qplatformwindow_p.h>
#endif

namespace {
const QString endpoint = "/org/library/Window";

QString nameFor(const QString &canonicalPath)
{
    // Session buses can span several graphical logins. Avoid exposing book
    // titles or filesystem paths in the bus name.
    QByteArray key = qgetenv("WAYLAND_DISPLAY");
    if (!canonicalPath.isEmpty()) {
        key += '\0';
        key += canonicalPath.toUtf8();
    }
    const auto prefix = canonicalPath.isEmpty() ? "org.library.Shelf.s" : "org.library.Reader.b";
    return prefix + QString::fromLatin1(QCryptographicHash::hash(key,QCryptographicHash::Sha256).toHex());
}

}

// Keep the registration alive through ownership arbitration, even if the
// picker window closes before the worker gets its reply.
struct DesktopInstance::Registration {
    QString service;
    ~Registration()
    {
        if (!service.isEmpty()) QDBusConnection::sessionBus().unregisterService(service);
    }

    Start claim(const QString &book, const QString &directory, const QString &token)
    {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            qWarning("No desktop session bus. Window reuse is unavailable.");
            return Start::Primary;
        }
        const QFileInfo info(book);
        const auto canonical = book.isEmpty() ? QString{} : info.canonicalFilePath();
        const auto name = nameFor(!book.isEmpty() && canonical.isEmpty() ? info.absoluteFilePath() : canonical);
        const reliquary::Activation target{name, endpoint, "org.library.Window", token, directory};
        const auto result = target.claim(3000);
        if (result == Start::Primary) service = name;
        if (result == Start::Failed) qWarning("Could not contact the existing Library window.");
        return result;
    }
};

bool DesktopInstance::publish()
{
    auto bus = QDBusConnection::sessionBus();
    if (registration) return false;
    if (bus.isConnected() && !bus.registerObject(endpoint,this,QDBusConnection::ExportScriptableSlots))
        return false;
    registration = std::make_shared<Registration>();
    return true;
}

DesktopInstance::~DesktopInstance()
{
    if (registration) QDBusConnection::sessionBus().unregisterObject(endpoint);
}

DesktopInstance::Start DesktopInstance::start(const QString &book, const QString &directory)
{
    if (!publish()) return Start::Failed;
    return registration->claim(book,directory,qEnvironmentVariable("XDG_ACTIVATION_TOKEN"));
}

void DesktopInstance::claimSelection(const QString &file)
{
    if (file.isEmpty() || !publish()) return emit selectionResolved({});
    // The standalone picker already has a visible window. Both resolving
    // the selected path and waiting for another reader belong off its loop.
    auto *reply = new QFutureWatcher<Start>(this);
    connect(reply,&QFutureWatcher<Start>::finished,this,[this,reply,file] {
        reply->deleteLater();
        emit selectionResolved(reply->result() == Start::Primary ? file : QString{});
    });
    reply->setFuture(QtConcurrent::run([lease=registration,file,token=qEnvironmentVariable("XDG_ACTIVATION_TOKEN")] {
        return lease->claim(file,{},token);
    }));
}

void DesktopInstance::attach(QWindow *target, Shelf *model)
{
    window = target;
    shelf = model;
    if (shelf) {
        connect(shelf,&Shelf::busyChanged,this,&DesktopInstance::openRequested,Qt::QueuedConnection);
        openRequested();
    }
}

void DesktopInstance::openRequested()
{
    if (pendingDirectory.isEmpty() || shelf->busy()) return;
    const auto directory = std::exchange(pendingDirectory,{});
    if (directory != shelf->root())
        shelf->open(QUrl::fromLocalFile(directory));
}

void DesktopInstance::Activate(const QString &token, const QString &directory)
{
    if (!directory.isEmpty() && QDir::isAbsolutePath(directory)) pendingDirectory = directory;
    if (shelf) {
        openRequested();
        shelf->requestRefresh();
    }
    if (!window) return;
    // Qt's xdg-shell integration consumes this one-shot token on show or
    // requestActivate. Restore minimized fullscreen/maximized state intact.
    if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN",token.toUtf8());
    if (window->windowStates().testFlag(Qt::WindowMinimized))
        window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
    if (!window->isVisible()) window->show();
    else window->requestActivate();
    if (!token.isEmpty()) qunsetenv("XDG_ACTIVATION_TOKEN");
}

void DesktopInstance::activateBook(const QString &path, const QString &token)
{
    // This runs on the shelf UI thread. Never wait on a rendering process.
    reliquary::Activation{nameFor(path), endpoint, "org.library.Window", token, {}}.forward();
}

void DesktopInstance::withToken(QObject *context, std::function<void(QString)> ready)
{
#ifdef Q_OS_LINUX
    auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    auto *focus = QGuiApplication::focusWindow();
    using Wayland = QNativeInterface::Private::QWaylandWindow;
    auto *surface = focus ? focus->nativeInterface<Wayland>() : nullptr;
    if (surface && app && app->lastInputSerial()) {
        // Pass the compositor's grant from the clicked shelf to the reader.
        // A missing reply must never prevent a book from opening.
        auto *timer = new QTimer(context);
        timer->setSingleShot(true);
        const auto finish = [timer,ready](const QString &token) {
            if (!timer->isActive()) return;
            timer->stop();
            timer->deleteLater();
            ready(token);
        };
        connect(surface,&Wayland::xdgActivationTokenCreated,timer,finish);
        connect(timer,&QTimer::timeout,timer,[timer,ready] { timer->deleteLater(); ready({}); });
        timer->start(250);
        surface->requestXdgActivationToken(app->lastInputSerial());
        return;
    }
#else
    Q_UNUSED(context);
#endif
    ready({});
}
