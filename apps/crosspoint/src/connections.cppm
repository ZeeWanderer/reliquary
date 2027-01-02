module;
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <functional>

export module crosspoint.connections;
export import crosspoint.hardware;

export namespace crosspoint
{
QString deviceId(const QString &product, const QString &serial, const QString &fallback = {});
// Milliseconds until the next inventory, or zero once the current
// attachments have resolved or exhausted their short startup retries.
int identityRetry(const QVariantList &devices, QMap<QString, int> &attempts);

// An empty reader projects the saved associations without opening hardware.
// Return the provider's canonical physical serial, or empty on failure.
// Resolution scopes it to a vendor and family before assigning an owner.
using UnitReader = std::function<QString(const QVariantMap &)>;
QVariantList resolveConnections(QVariantList devices, const QString &directory, const UnitReader &read = {});

// A serial-less USB interface has no durable route. Only a passive inventory
// can use the session's observation of this exact kernel attachment.
QString usbObservation(const QString &directory, const QString &instance, const QString &owner);
QVariantList inspectConnections(QVariantList devices, const QString &directory,
                                const std::function<QStringList()> &observations);
}
