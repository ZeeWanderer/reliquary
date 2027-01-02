module;
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

export module crosspoint.support;

export namespace crosspoint
{
struct KeyboardAccess {
    bool lighting{}, typing{}, assignments{}, gameMode{}, visualizer{};
    QJsonObject fields() const;
};
QMap<QString, KeyboardAccess> savedKeyboardAccess(const QJsonObject &index);
bool rosterSettingsChanged(const QJsonObject &before, const QJsonObject &after);
QString deviceInstrument(const QVariantMap &row);
QVariantList devicePanels(const QVariantMap &row, const QStringList &remembered = {});
QJsonObject deviceSummary(const QVariantMap &row);
}
