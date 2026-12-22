module;
#include <QString>
#include <QtGui/qwindowdefs.h>

export module reliquary.activation;

export namespace reliquary {
enum class Start { Primary, Forwarded, Failed };

void activateWindow(QWindow *window, const QString &token);

struct Activation {
    QString service, path, interface;
    QString token, directory;
    Start claim(int timeoutMs) const;
    void forward() const;
};
}
