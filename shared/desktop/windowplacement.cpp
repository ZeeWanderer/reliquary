#include "windowplacement.h"

#ifdef RELIQUARY_PLASMA
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QFile>
#include <QFileInfo>
#include <QQuickGraphicsConfiguration>
#include <QStandardPaths>
#include <linux/magic.h>
#include <sys/vfs.h>
#endif
#include <QEvent>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>

import reliquary.placement;
import reliquary.settings;
import reliquary.jobs;

#ifdef RELIQUARY_PLASMA
// Qt saves its automatic pipeline cache with QSaveFile::commit on the render
// thread while the window tears down. Keep it warm across launches without
// letting a disk flush hold the scene graph. Respect explicit cache choices.
static void sessionPipelineCache(QQuickWindow *scene, QString role)
{
    auto config = scene->graphicsConfiguration();
    if (!config.isAutomaticPipelineCacheEnabled() || !config.pipelineCacheLoadFile().isEmpty()
        || !config.pipelineCacheSaveFile().isEmpty()
        || QQuickWindow::graphicsApi() != QSGRendererInterface::Vulkan)
        return;
    config.setAutomaticPipelineCache(false);
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    struct statfs fs{};
    if (!runtime.isEmpty() && ::statfs(QFile::encodeName(runtime).constData(), &fs)==0
        && fs.f_type==TMPFS_MAGIC) {
        auto app = QGuiApplication::desktopFileName();
        if (app.isEmpty()) app = QCoreApplication::applicationName();
        if (role.isEmpty()) role = "preview";
        const auto path = runtime + "/reliquary-" + app.replace('/', '-') + "-"
                          + role.replace('/', '-') + ".qpc";
        if (QFileInfo::exists(path)) config.setPipelineCacheLoadFile(path);
        config.setPipelineCacheSaveFile(path);
    }
    scene->setGraphicsConfiguration(config);
}

// KWin owns global coordinates on Wayland. Only its script can exchange
// the normal rectangle, and only with the primary window in this process.
class PlacementBridge final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.reliquary.Placement")
public:
    PlacementBridge(QObject *parent, QString &position, QSize size)
        : QObject(parent), position(position), size(size)
    {
        auto bus = QDBusConnection::sessionBus();
        auto *watcher = new QDBusServiceWatcher("org.kde.KWin", bus,
                                              QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
                [this](const QString &, const QString &, const QString &id) {
                    ownerChanged=true;
                    compositor=id;
                });
        if (!bus.registerObject("/org/reliquary/Placement",this,QDBusConnection::ExportScriptableSlots)) return;
        const auto daemon=[](const QString &method) {
            return QDBusMessage::createMethodCall("org.freedesktop.DBus","/org/freedesktop/DBus",
                                                  "org.freedesktop.DBus",method);
        };
        // Keep both requests ordered on one connection. Ignore a late owner
        // answer if the compositor changed while it was in flight.
        auto owner=daemon("GetNameOwner");
        owner << QStringLiteral("org.kde.KWin");
        auto *pending=new QDBusPendingCallWatcher(bus.asyncCall(owner),this);
        connect(pending,&QDBusPendingCallWatcher::finished,this,[this](auto *call) {
            const QDBusPendingReply<QString> reply=*call;
            call->deleteLater();
            if (!ownerChanged && !reply.isError()) compositor=reply.value();
        });
        auto registration=daemon("RequestName");
        registration << ("org.reliquary.Placement.p"+QString::number(QCoreApplication::applicationPid()))
                     << uint(4); // DBUS_NAME_FLAG_DO_NOT_QUEUE
        bus.asyncCall(registration);
    }

public slots:
    Q_SCRIPTABLE void Remember(const QString &value, const QDBusMessage &call)
    {
        if (value.size() <= 512 && fromKWin(call)) position = value;
    }

    Q_SCRIPTABLE QString Restore(const QDBusMessage &call, int &width, int &height) const
    {
        // The app owns size, including auto-fit panels and reader margins.
        // KWin only needs to remember the output and logical coordinates.
        const bool allowed = fromKWin(call);
        width = allowed ? size.width() : 0;
        height = allowed ? size.height() : 0;
        return allowed ? position : QString{};
    }

private:
    bool fromKWin(const QDBusMessage &call) const
    {
        return !compositor.isEmpty() && call.service() == compositor;
    }

    bool ownerChanged=false;
    QString compositor;
    QString &position;
    const QSize size;
};
#include "windowplacement.moc"
#endif

static void createExpandedSurface(QWindow *host, QSize viewport)
{
    if (host->handle() || !host->flags().testFlag(Qt::ExpandedClientAreaHint)) return;
    // Cocoa centers the content, then adds the title bar. Keep the viewport
    // on every native creation, including after close() on a retained window.
    host->create();
    if (host->size() != viewport) host->resize(viewport);
}

void WindowPlacement::open(QWindow *host, const QString &role, QSize opening)
{
    if (!host) return;
    if (window) {
        if (window != host || host->isVisible()) return;
        // Cocoa removes the title bar from the reported size after hiding.
        // Reuse the viewport sampled before the surface was torn down.
        createExpandedSurface(host, framed() ? normalSurfaceSize() : host->size());
        host->show();
        return;
    }
    window = host;
    if (auto *scene=qobject_cast<QQuickWindow *>(host)) {
#ifdef RELIQUARY_PLASMA
        sessionPipelineCache(scene,role);
#endif
        if (qEnvironmentVariableIsSet("RELIQUARY_JOB_TRACE"))
            connect(scene,&QQuickWindow::frameSwapped,this,reliquary::jobs::frameSwapped,Qt::QueuedConnection);
    }
    normal = opening;
    bool resumeSession = true;
    if (!role.isEmpty()) {
        group = "windows/" + role;
        reliquary::Settings settings;
        settings.beginGroup(group);
        auto size = settings.value("normalSize").toSize();
        if (size.isEmpty()) {
            // Older versions could save a fullscreen configure as the normal
            // size. Only discard this ambiguous value during migration.
            size = settings.value("size").toSize();
            if (size == host->screen()->size()) {
                size = {};
                // KWin also retained the same incorrect geometry.
                resumeSession = false;
            }
        }
        if (!size.isEmpty()) {
            normal = size;
            if (!manual) {
                manual = true;
                emit manualChanged();
            }
        }
        fromMaximized = settings.value("maximized", false).toBool();
        if (fromMaximized) normalPosition = settings.value("normalPosition").toString();
        if (settings.value("fullscreen", false).toBool()) mode = QWindow::FullScreen;
        else if (fromMaximized) mode = QWindow::Maximized;
        awaitingNormal = mode != QWindow::Windowed;
        emit modeChanged();
    }

    window->resize(normalSurfaceSize());
    createExpandedSurface(host, host->size());
    if (!reliquary::settingsLoaded()) {
        // The applied opening can be clamped to the available screen.
        // Use that actual normal size as the baseline for later edits.
        provisional = true;
        normal = window->size() - QSize(0, verticalMargins);
    }
    if (!group.isEmpty()) {
        if (awaitingNormal && QGuiApplication::platformName().startsWith("wayland"))
            host->installEventFilter(this);
        [[maybe_unused]] const bool primary = reliquary::restorePlacement(host, group, resumeSession);
#ifdef RELIQUARY_PLASMA
        if (primary) new PlacementBridge(this, normalPosition, window->size());
#endif
        connect(qGuiApp, &QCoreApplication::aboutToQuit, this, [this] {
            if (window && window->isVisible()) save();
        });
        // KWin can send size before state in separate configure events.
        // Sample settled resizes for compositor-initiated mode changes.
        // App controls and close take a final synchronous sample below.
        auto *settled = new QTimer(this);
        settled->setSingleShot(true);
        settled->setInterval(100);
        connect(settled, &QTimer::timeout, this, [this] {
            // Cocoa can report a smaller, hidden content rect after save().
            if (window && window->isVisible()) rememberSize();
        });
        connect(host, &QWindow::widthChanged, settled, [settled] { settled->start(); });
        connect(host, &QWindow::heightChanged, settled, [settled] { settled->start(); });
    }
    connect(host, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible) save();
    });
    connect(host, &QWindow::visibilityChanged, this, &WindowPlacement::observeMode);
    if (fullscreen()) host->showFullScreen();
    else if (maximized()) host->showMaximized();
    else host->showNormal();
}

void WindowPlacement::observeMode(QWindow::Visibility visibility)
{
    // Minimization changes visibility, but the compositor still animates
    // the last presented scene. Keep its frame and insets exactly as drawn.
    if (visibility == QWindow::Hidden || visibility == QWindow::Minimized || visibility == mode)
        return;
    modeEdited = true;
    fromMaximized = mode == QWindow::Maximized;
    mode = visibility;
    emit modeChanged();
    if (awaitingNormal && mode == QWindow::Windowed && !QGuiApplication::platformName().startsWith("wayland"))
        restoreAfterStateChange();
}

QSize WindowPlacement::normalSurfaceSize() const
{
    // Fit when applying, so opening fullscreen on a smaller monitor and
    // closing there leaves the saved logical viewport intact.
    const auto viewport = normal.boundedTo(window->screen()->availableGeometry().size());
    return (viewport + QSize(0, verticalMargins)).expandedTo(window->minimumSize());
}

void WindowPlacement::acceptNormalSize()
{
    window->removeEventFilter(this);
    awaitingNormal = false;
    emit modeChanged();
}

bool WindowPlacement::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == window && window->windowState() == Qt::WindowNoState) {
        // showNormal() changes visibility before Wayland supplies geometry.
        // Add the frame on the first correctly sized buffer, never on the
        // outgoing fullscreen image that KWin uses for its crossfade.
        if (event->type() == QEvent::Resize && mode == QWindow::Windowed &&
            window->size() == normalSurfaceSize())
            acceptNormalSize();
        else if (event->type() == QEvent::WindowStateChange) {
            if (mode == QWindow::Windowed) {
                // KWin may have retained the maximized extent. Correct it
                // before Qt Quick can produce a display-sized normal frame.
                const auto size = normalSurfaceSize();
                if (window->size() != size) window->resize(size);
                if (awaitingNormal && window->size() == size) acceptNormalSize();
            } else {
                restoreAfterStateChange();
            }
        }
    }
    return false;
}

void WindowPlacement::restoreAfterStateChange()
{
    // Fallback for an unchanged extent, a different screen or a backend
    // without placement restoration. Allow intermediate states to settle.
    QMetaObject::invokeMethod(this, [this] {
        if (!window || !awaitingNormal || mode != QWindow::Windowed || window->windowState() != Qt::WindowNoState)
            return;
        acceptNormalSize();
        const auto target = normalSurfaceSize();
        if (window->size() != target) window->resize(target);
    }, Qt::QueuedConnection);
}

void WindowPlacement::rememberSize()
{
    if (!window || !framed() || window->windowState() != Qt::WindowNoState) return;
    const auto size = window->size() - QSize(0, verticalMargins);
    if (size.isEmpty()) return;
    if (manual && size != normal) normalEdited = true;
    normal = size;
}

void WindowPlacement::save()
{
    if (!window) return;
    rememberSize();
    if (group.isEmpty()) return;
    // A cold window can be maximized or fullscreened before settings arrive.
    // Its mode is an independent edit. Keep the previous normal bounds until
    // the user resizes, even if the settings read completed before close.
    const bool saveNormal = !provisional || normalEdited;
    if (!saveNormal && !modeEdited) return;
    reliquary::Settings settings;
    settings.beginGroup(group);
    if (saveNormal) {
        settings.remove("size");
        if (!manual) settings.remove("normalSize");
        else settings.setValue("normalSize", normal);
    }
    settings.setValue("maximized", maximized());
    // A provisional map skipped the KWin bridge and has no position sample.
    if (!provisional) {
        if (maximized() && !normalPosition.isEmpty()) settings.setValue("normalPosition", normalPosition);
        else settings.remove("normalPosition");
    }
    settings.setValue("fullscreen", fullscreen());
    if (saveNormal && framed() && !QGuiApplication::platformName().startsWith("wayland"))
        settings.setValue("position", window->position());
}

void WindowPlacement::minimize()
{
    rememberSize();
    window->setWindowStates(window->windowStates() | Qt::WindowMinimized);
}

void WindowPlacement::toggleFullscreen()
{
    if (fullscreen()) {
        // KWin needs the fullscreen request removed before maximizing again.
        const bool restore = maximized();
        window->showNormal();
        if (restore) window->showMaximized();
    } else {
        rememberSize();
        window->showFullScreen();
    }
}

void WindowPlacement::toggleMaximized()
{
    if (fullscreen()) toggleFullscreen();
    else if (maximized()) window->showNormal();
    else {
        rememberSize();
        window->showMaximized();
    }
}
