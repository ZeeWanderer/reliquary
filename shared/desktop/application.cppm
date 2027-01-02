module;
#include <QGuiApplication>
#include <QWindow>

export module reliquary.application;

export namespace reliquary {
QGuiApplication desktopApplication(int &argc, char **argv);
// Install on the primary surface. Keep the app's existing last-window policy.
void watchClose(QWindow *window, bool temporaryTray=true);
void recoverClose();
// For an app that has already resolved its own close and discard guards.
void finishClose(int code);
}
