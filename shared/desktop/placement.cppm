module;
#include <QWindow>

export module reliquary.placement;

export namespace reliquary {
// True only for the owner of the Wayland session for this role.
bool restorePlacement(QWindow *window, const QString &group, bool resumeSession);
}
