module;
#include <QString>
#include <QVariant>

export module multitap.local;

export namespace multitap::local
{
QString steamRoot();
// A live client returns its PID. Zero means absent, negative means unknown.
int clientPid();
int registeredPid();
QString title(const QString &root, const QString &app);
QVariantList games(const QString &root);
bool installed(const QString &root, const QString &app);
}
