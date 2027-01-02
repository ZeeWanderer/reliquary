module;
#include <QJsonObject>
#include <QString>
#include <QStringList>

export module crosspoint.animations;

export namespace crosspoint::animations
{
// Opening a draft generates an independent, editable series of keyframes.
QStringList names();
QJsonObject create(const QString &name);
}
