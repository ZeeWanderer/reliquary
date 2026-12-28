module;
#include <QWindow>
#include <functional>

export module reliquary.windowchrome;

export namespace reliquary::windowchrome {
// Set the flags before creating the surface. The inset is measured in
// window coordinates once the system has laid out its controls.
Qt::WindowFlags flags();
void track(QWindow *window, QObject *owner, std::function<void(int)> insetChanged);
}
