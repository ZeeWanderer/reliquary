module;
#include <QStringList>
#include <QVariant>

export module crosspoint.catalogscan;

export namespace crosspoint::catalog
{
// Run on the editor worker. Only the caller selects the Steam and XDG roots.
QVariantList scan(const QString &steam, const QStringList &desktopRoots);
}
