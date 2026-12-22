module;
#include <QGuiApplication>
#include <QLockFile>
#include <QQuickWindow>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <memory>
#include <utility>
#ifdef Q_OS_LINUX
#include <QtGui/private/qguiapplication_p.h>
#include <QtGui/private/qsessionmanager_p.h>
#include <QtGui/qpa/qplatformintegration.h>
#include <QtGui/qpa/qplatformsessionmanager.h>
#include <QtGui/qpa/qplatformwindow.h>
#include <QtGui/qpa/qplatformwindow_p.h>
#endif

module reliquary.placement;

void reliquary::restorePlacement(QWindow *window, const QString &group, bool resumeSession)
{
    QSettings settings;
    settings.beginGroup(group);
    if (!QGuiApplication::platformName().startsWith("wayland")) {
        const auto position = settings.value("position");
        if (position.isValid() && QGuiApplication::screenAt(position.toPoint()))
            window->setPosition(position.toPoint());
        return;
    }
#ifdef Q_OS_LINUX
    // Wayland owns coordinates. Give KWin a stable xdg_toplevel name before
    // mapping the surface. A second reader must never replace the first
    // reader's live compositor session.
    const auto role = QGuiApplication::desktopFileName();
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (role.isEmpty() || runtime.isEmpty() || qGuiApp->sessionId().isEmpty()) return;
    auto lock = std::make_shared<QLockFile>(runtime + "/" + role + "-placement.lock");
    lock->setStaleLockTime(0);
    if (!lock->tryLock()) return;
    window->create();
    auto *native = window->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    if (!native) return;
    QObject::connect(window, &QObject::destroyed, [lock] { lock->unlock(); });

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
        if (!app->session_manager) return;
        auto *manager = static_cast<QSessionManagerPrivate *>(QObjectPrivate::get(app->session_manager));
        auto *backend = app->platformIntegration()->createPlatformSessionManager(id, qGuiApp->sessionKey());
        if (!backend) return;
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

    // KWin snapshots the requested geometry when the xdg_toplevel is
    // destroyed. Release the expanded state just before unmapping so the
    // compositor retains the normal position and size. Leave Qt's public
    // state and the last rendered frame untouched during the close.
    QObject::connect(window, &QWindow::visibleChanged, window, [window](bool visible) {
        if (!visible && window->handle() &&
            (window->windowStates() & (Qt::WindowFullScreen | Qt::WindowMaximized)))
            window->handle()->setWindowState(Qt::WindowNoState);
    });
#endif
}
