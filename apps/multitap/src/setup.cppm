module;
#include <QString>
#include <QVariant>

export module multitap.setup;

export namespace multitap::setup
{
QString launchPath();
QString problem(const QString &status);
QString option(const QString &launcher);
// One explicit Settings action. Refuse modified or unrelated profiles.
bool configureScope(const QString &root, const QString &owner, const QString &launcher, unsigned id, bool enable);
// Read on demand outside the UI thread. Never expose saved launch arguments.
QVariantMap inspect(const QString &root, const QString &owner, const QString &launcher, const QString &game);
}
