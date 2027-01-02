module;
#include <QJsonObject>
#include <QString>

export module crosspoint.inspection;

export namespace crosspoint::inspection
{
// One request reads current files. No snapshots or device watches survive
// between requests, even on an idle MCP pipe.
QJsonObject query(const QString &directory, const QString &tool, const QJsonObject &arguments);
}
