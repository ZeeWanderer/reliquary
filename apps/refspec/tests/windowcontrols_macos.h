#pragma once

class QWindow;
class QString;

void checkTrafficLights(QWindow *window, double contentLeft);
void cancelFolderSheet(QWindow *window);
void checkFullScreenShortcut(QWindow *window);
bool nativeWindowAction(QWindow *window, const QString &action);
