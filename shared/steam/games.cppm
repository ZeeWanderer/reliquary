module;
#include <QString>
#include <QVariant>

export module reliquary.steamgames;

export namespace reliquary::steamgames
{
QString steamRoot();
QString title(const QString &root, const QString &app);
QVariantList games(const QString &root);
// As games(), with optional LastPlayed (Unix seconds) and SizeOnDisk (bytes).
QVariantList catalog(const QString &root);
QString gameDirectory(const QString &root, const QString &app);
bool installed(const QString &root, const QString &app);
}
