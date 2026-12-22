#include "windowplacement.h"

#include <QEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QTimer>

import reliquary.placement;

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
        if (settings.value("fullscreen", false).toBool()) mode = QWindow::FullScreen;
        else if (fromMaximized) mode = QWindow::Maximized;
        awaitingNormal = !framed();
        emit modeChanged();
    }

    applyNormalSize();
    if (!group.isEmpty()) {
        if (awaitingNormal && QGuiApplication::platformName().startsWith("wayland"))
            host->installEventFilter(this);
        reliquary::restorePlacement(host, group, resumeSession);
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
    if (awaitingNormal && framed() && !QGuiApplication::platformName().startsWith("wayland"))
        restoreAfterStateChange();
}

void WindowPlacement::applyNormalSize()
{
    // Fit when applying, so opening fullscreen on a smaller monitor and
    // closing there leaves the saved logical viewport intact.
    const auto viewport = normal.boundedTo(window->screen()->availableGeometry().size());
    window->resize((viewport + QSize(0, verticalMargins)).expandedTo(window->minimumSize()));
}

bool WindowPlacement::eventFilter(QObject *watched, QEvent *event)
{
    // On Wayland showNormal() changes visibility immediately. KWin can
    // still configure the old fullscreen extent before Qt delivers the
    // platform state change. Resizing on visibility alone loses that race.
    if (watched == window && event->type() == QEvent::WindowStateChange
        && window->windowState() == Qt::WindowNoState)
        restoreAfterStateChange();
    return false;
}

void WindowPlacement::restoreAfterStateChange()
{
    // Finish processing the configure and any intermediate Windowed
    // state on the way from fullscreen back to maximized.
    QMetaObject::invokeMethod(this, [this] {
        if (!window || !awaitingNormal || !framed() || window->windowState() != Qt::WindowNoState)
            return;
        window->removeEventFilter(this);
        applyNormalSize();
        awaitingNormal = false;
    }, Qt::QueuedConnection);
}

void WindowPlacement::rememberSize()
{
    if (!window || awaitingNormal || !framed() || window->windowState() != Qt::WindowNoState) return;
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
