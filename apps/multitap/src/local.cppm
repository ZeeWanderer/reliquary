module;
#include <QString>
#include <QVariant>

export module multitap.local;

export namespace multitap::local
{
QString steamRoot();
// Only a registered client has a positive PID. Zero means confirmed absent.
constexpr int Unknown = -1, Starting = -2;
int clientPid();
int registeredPid();
QString title(const QString &root, const QString &app);
QVariantList games(const QString &root);
bool installed(const QString &root, const QString &app);
}
