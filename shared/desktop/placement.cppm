module;
#include <QWindow>

export module reliquary.placement;

export namespace reliquary {
void restorePlacement(QWindow *window, const QString &group, bool resumeSession);
}
