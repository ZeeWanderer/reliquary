module;
#include <QGuiApplication>
#include <QQuickWindow>
#include <QDir>
#include <QScopeGuard>

module reliquary.application;

namespace reliquary {
QGuiApplication desktopApplication(int &argc, char **argv)
{
#ifdef Q_OS_LINUX
    // Choose the API before any Qt Quick window, including a dialog, can
    // initialize the scene graph. Leave explicit test backends alone.
    if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND") && !qEnvironmentVariableIsSet("QT_QUICK_BACKEND"))
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);
#endif
#ifdef Q_OS_MACOS
    // Finder doesn't run the shell profile. Keep the caller's tool order
    // and let Git subprocesses find helpers such as git-lfs too.
    const auto inherited = qgetenv("PATH");
    auto paths = (inherited.isEmpty() ? QByteArray("/usr/bin:/bin:/usr/sbin:/sbin") : inherited).split(':');
    for (const auto *path : {"/opt/homebrew/bin", "/usr/local/bin"})
        if (!paths.contains(path) && QDir(path).exists()) paths.append(path);
    qputenv("PATH", paths.join(':'));
#endif
#ifdef RELIQUARY_PLASMA
    const bool preferWayland = !qEnvironmentVariableIsSet("QT_QPA_PLATFORM")
        && !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
    if (preferWayland) qputenv("QT_QPA_PLATFORM", "wayland");

    // The kit ships Qt's portal theme. The session chooses the native
    // backend, so the kit never has to load the system's Qt plugins.
    const auto platform = qgetenv("QT_QPA_PLATFORM");
    const bool desktop = platform.isEmpty() || platform.startsWith("wayland") || platform.startsWith("xcb");
    const bool preferPortal = desktop && !qEnvironmentVariableIsSet("QT_QPA_PLATFORMTHEME")
        && !qEnvironmentVariableIsSet("QT_NO_XDG_DESKTOP_PORTAL")
        && !QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    if (preferPortal) qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");

    // Only Qt's constructor needs these defaults. Leave the environment
    // of child processes (editors, Git hooks, Steam) as we found it.
    const auto restore = qScopeGuard([=] {
        if (preferPortal) qunsetenv("QT_QPA_PLATFORMTHEME");
        if (preferWayland) qunsetenv("QT_QPA_PLATFORM");
    });
#endif
    return QGuiApplication(argc, argv);
}
}
