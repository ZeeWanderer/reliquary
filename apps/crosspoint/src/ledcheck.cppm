module;
#include <QJsonObject>
#include <QString>

export module crosspoint.ledcheck;

export namespace crosspoint::led
{
// Reports contain only status codes. Never load, launch or expose the
// filenames in a game's registry.
QJsonObject inspectPrefix(const QString &prefix);
QJsonObject inspectSteam(const QString &root, const QString &appId);
}
