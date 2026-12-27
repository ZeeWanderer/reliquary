module;
#include <QGuiApplication>
#include <QQuickWindow>
#include <QScreen>
#include <QScopeGuard>
#include <QTimer>
#include <memory>
#include <utility>
#ifdef RELIQUARY_PLASMA
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstring>
#include <QPlatformSurfaceEvent>
#include <QtGui/private/qguiapplication_p.h>
#include <QtGui/private/qsessionmanager_p.h>
#include <QtGui/qpa/qplatformintegration.h>
#include <QtGui/qpa/qplatformsessionmanager.h>
#include <QtGui/qpa/qplatformwindow.h>
#include <QtGui/qpa/qplatformwindow_p.h>
#endif

module reliquary.placement;
import reliquary.settings;

#ifdef RELIQUARY_PLASMA
// KWin snapshots the requested bounds when Qt destroys the xdg_toplevel.
// Releasing fullscreen in visibleChanged(false) is too early. While those
// handlers save state, KWin can start a second animation over the close.
class WaylandUnmap final : public QObject {
public:
    using QObject::QObject;

private:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        auto *window = static_cast<QWindow *>(watched);
        // A pending frame callback can report lost exposure before Hidden.
        // Wait for the final expose sent by Qt Wayland when removing the role.
        const bool unmapping = event->type() == QEvent::Expose &&
            window->visibility() == QWindow::Hidden && !window->isExposed();
        // A nested quit during hide can destroy the surface directly.
        const bool destroying = event->type() == QEvent::PlatformSurface &&
            static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() ==
                QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed;
        if (unmapping || destroying) {
            window->removeEventFilter(this);
            if (!window->isVisible() && window->handle())
                window->handle()->setWindowState(window->windowStates() & Qt::WindowMaximized);
        }
        return false;
    }
};
#endif

bool reliquary::restorePlacement(QWindow *window, const QString &group, bool resumeSession)
{
    reliquary::Settings settings;
    settings.beginGroup(group);
    if (!QGuiApplication::platformName().startsWith("wayland")) {
        const auto position = settings.value("position");
        if (position.isValid() && QGuiApplication::screenAt(position.toPoint()))
            window->setPosition(position.toPoint());
        return false;
    }
#ifdef RELIQUARY_PLASMA
    // Wayland owns coordinates. Give KWin a stable xdg_toplevel name before
    // mapping the surface. A second reader must never replace the first
    // reader's live compositor session.
    const auto role = QGuiApplication::desktopFileName();
    if (role.isEmpty() || qGuiApp->sessionId().isEmpty() || !settingsLoaded()) return false;
    // A Linux abstract socket is a process lease with no filesystem lookup,
    // sync or stale lock cleanup during first map or last window destruction.
    const auto name = "reliquary.placement." + QByteArray::number(getuid()) + "." + role.toUtf8();
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (size_t(name.size()) >= sizeof(address.sun_path)) return false;
    std::memcpy(address.sun_path+1, name.constData(), name.size());
    const auto fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    auto lease = qScopeGuard([fd] { ::close(fd); });
    if (::bind(fd, reinterpret_cast<sockaddr *>(&address),
               offsetof(sockaddr_un, sun_path) + 1 + name.size()) < 0) return false;
    window->create();
    auto *native = window->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    if (!native) return false;
    QObject::connect(window, &QObject::destroyed, [fd] { ::close(fd); });
    lease.dismiss();

    // The pinned Qt kit accepts -session only at application startup. Wait
    // until activation has selected the primary instance, before the first
    // surface gets its role, so forwarding a launch cannot steal its session.
    // Older expanded sessions stored the display-sized rectangle as KWin's
    // restore target. Only migrate a session last closed in windowed mode.
    auto id = settings.value("normalSession").toString();
    if (id.isEmpty() && !settings.value("fullscreen").toBool() && !settings.value("maximized").toBool())
        id = settings.value("session").toString();
    if (resumeSession && !id.isEmpty() && id.toUtf8().size() < 4096 && !qGuiApp->isSessionRestored()
        && id != qGuiApp->sessionId()) {
        auto *app = QGuiApplicationPrivate::instance();
        if (!app->session_manager) return false;
        auto *manager = static_cast<QSessionManagerPrivate *>(QObjectPrivate::get(app->session_manager));
        auto *backend = app->platformIntegration()->createPlatformSessionManager(id, qGuiApp->sessionKey());
        if (!backend) return false;
        delete std::exchange(manager->platformSessionManager, backend);

        // KWin can also restore minimization. An explicit launch should
        // bring the window forward. KWin applies the saved state after
        // the first buffer swap, so allow its configure to arrive first.
        if (auto *scene = qobject_cast<QQuickWindow *>(window)) {
            QObject::connect(scene, &QQuickWindow::frameSwapped, scene, [scene] {
                QTimer::singleShot(100, scene, [scene] {
                    if (scene->isVisible() && !QGuiApplication::focusWindow()
                        && scene->windowState() != Qt::WindowMinimized)
                        scene->requestActivate();
                });
            }, Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
        }
    }
    native->setSessionRestoreId(role);
    settings.remove("session");
    settings.setValue("normalSession", qGuiApp->sessionId());

    auto *unmap = new WaylandUnmap(window);
    QObject::connect(window, &QWindow::visibleChanged, unmap, [window, unmap](bool visible) {
        if (!visible && window->handle() && window->windowStates().testFlag(Qt::WindowFullScreen))
            window->installEventFilter(unmap);
    });
    return true;
#else
    return false;
#endif
}
