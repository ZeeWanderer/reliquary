#include "windowplacement.h"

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
    if (!role.isEmpty()) {
        group = "windows/" + role;
        QSettings settings;
        settings.beginGroup(group);
        const auto size = settings.value("size").toSize();
        if (size.isValid() && !size.isEmpty()) {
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

    const auto area = host->screen()->availableGeometry();
    normal = normal.boundedTo(area.size()).expandedTo(host->minimumSize());
    host->resize(normal);
    if (!group.isEmpty()) {
        reliquary::restorePlacement(host, group);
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
    // A window mapped directly at full size has no previous normal
    // geometry in Qt. Finish processing the first restore before resizing,
    // including a possible transition through Windowed back to Maximized.
    if (awaitingNormal && framed()) {
        QTimer::singleShot(0, this, [this] {
            if (!window || !framed() || !awaitingNormal) return;
            awaitingNormal = false;
            window->resize(normal + QSize(0, verticalMargins));
        });
    }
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
    if (!manual) settings.remove("size");
    else settings.setValue("size", normal);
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
