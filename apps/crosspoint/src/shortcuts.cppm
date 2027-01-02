module;
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <optional>
#include <stop_token>

export module crosspoint.shortcuts;

export namespace crosspoint::shortcuts
{
std::optional<QJsonObject> read(const QString &directory);
bool save(const QString &directory, const QJsonObject &before, const QJsonObject &after);
// Keep a shortcut editable while its target is uninstalled or unmounted.
bool executable(const QString &path);
QString validate(const QJsonObject &entry, bool checkTarget);
// Check a whole macro against one snapshot, without opening any target.
// Launch reads again because the next step may run much later. A macro
// supplies its checked targets to prevent retargeting an armed toggle.
QString preflight(const QString &directory, const QStringList &ids, QJsonObject *checked = nullptr);
// Keep simultaneous assignments in report order. Stop at the first
// failure or cancellation, including cancellation during target lookup.
QString launch(const QString &directory, const QStringList &ids, const QJsonObject &checked = {},
               std::stop_token stop = {});
}
