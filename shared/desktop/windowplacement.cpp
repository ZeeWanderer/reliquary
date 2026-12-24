#include "windowplacement.h"

#ifdef RELIQUARY_PLASMA
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#endif
#include <QEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QTimer>

import reliquary.placement;

#ifdef RELIQUARY_PLASMA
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
        if (bus.registerObject("/org/reliquary/Placement", this, QDBusConnection::ExportScriptableSlots))
            bus.registerService("org.reliquary.Placement.p" + QString::number(QCoreApplication::applicationPid()));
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
    static bool fromKWin(const QDBusMessage &call)
    {
        auto *bus = QDBusConnection::sessionBus().interface();
        return bus && !call.service().isEmpty() && call.service() == bus->serviceOwner("org.kde.KWin").value();
    }

    QString &position;
    const QSize size;
};
#include "windowplacement.moc"
#endif

void WindowPlacement::open(QWindow *host, const QString &role, QSize opening)
{
    if (!host || window) return;
    window = host;
    normal = opening;
    bool resumeSession = true;
    if (!role.isEmpty()) {
        group = "windows/" + role;
        QSettings settings;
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
    if (!group.isEmpty()) {
        if (awaitingNormal && QGuiApplication::platformName().startsWith("wayland"))
            host->installEventFilter(this);
        [[maybe_unused]] const bool primary = reliquary::restorePlacement(host, group, resumeSession);
#ifdef RELIQUARY_PLASMA
        if (primary) new PlacementBridge(this, normalPosition, window->size());
#endif
        connect(host, &QWindow::visibleChanged, this, [this](bool visible) {
            if (!visible) save();
        });
        connect(qGuiApp, &QCoreApplication::aboutToQuit, this, [this] {
            if (window && window->isVisible()) save();
        });
        // KWin can send size before state in separate configure events.
        // Sample settled resizes for compositor-initiated mode changes.
        // App controls and close take a final synchronous sample below.
        auto *settled = new QTimer(this);
        settled->setSingleShot(true);
        settled->setInterval(100);
        connect(settled, &QTimer::timeout, this, &WindowPlacement::rememberSize);
        connect(host, &QWindow::widthChanged, settled, [settled] { settled->start(); });
        connect(host, &QWindow::heightChanged, settled, [settled] { settled->start(); });
    }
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
    if (!size.isEmpty()) normal = size;
}

void WindowPlacement::save()
{
    if (!window || group.isEmpty()) return;
    rememberSize();
    QSettings settings;
    settings.beginGroup(group);
    settings.remove("size");
    if (!manual) settings.remove("normalSize");
    else settings.setValue("normalSize", normal);
    settings.setValue("maximized", maximized());
    if (maximized() && !normalPosition.isEmpty()) settings.setValue("normalPosition", normalPosition);
    else settings.remove("normalPosition");
    settings.setValue("fullscreen", fullscreen());
    if (framed() && !QGuiApplication::platformName().startsWith("wayland"))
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
