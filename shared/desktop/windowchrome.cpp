module;
#include <QGuiApplication>
#include <QPointer>
#include <QWindow>
#include <functional>
#ifdef Q_OS_MACOS
#include "cocoachrome.h"
#endif

module reliquary.windowchrome;

namespace reliquary::windowchrome {
Qt::WindowFlags flags()
{
#ifdef Q_OS_MACOS
    if (QGuiApplication::platformName() == "cocoa")
        return Qt::Window | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint;
#endif
    return Qt::Window | Qt::FramelessWindowHint;
}

void track(QWindow *window, QObject *owner, std::function<void(int)> insetChanged)
{
#ifdef Q_OS_MACOS
    if (!window || flags().testFlag(Qt::FramelessWindowHint)) return;
    const auto update = [window = QPointer(window), insetChanged] {
        if (!window || !window->isVisible() || !window->handle()) return;
        insetChanged(cocoaControlsInset(window));
    };
    QObject::connect(window, &QWindow::visibleChanged, owner, update);
    QObject::connect(window, &QWindow::safeAreaMarginsChanged, owner, update, Qt::QueuedConnection);
    QObject::connect(window, &QWindow::windowStateChanged, owner, update, Qt::QueuedConnection);
    update();
#endif
}
}
