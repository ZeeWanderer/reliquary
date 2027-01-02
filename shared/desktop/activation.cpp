module;
#include <QGuiApplication>
#include <QWindow>

module reliquary.activation;

namespace reliquary {
void activateWindow(QWindow *window, const QString &token)
{
    if (!window) return;
    // Qt consumes the one-shot grant on show or requestActivate. Never
    // leave a forwarded token available to later windows or child processes.
    if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
    if (window->windowStates().testFlag(Qt::WindowMinimized))
        window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
    if (!window->isVisible()) window->show();
    if (window->handle() && QGuiApplication::platformName() == "xcb") window->raise();
    window->requestActivate();
    if (!token.isEmpty()) qunsetenv("XDG_ACTIVATION_TOKEN");
}
}
