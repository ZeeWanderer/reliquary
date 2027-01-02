module;
#include <QString>
#include <QtGui/qwindowdefs.h>

export module reliquary.activation;

export import reliquary.instance;

export namespace reliquary {
void activateWindow(QWindow *window, const QString &token);
}
