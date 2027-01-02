module;
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>

export module crosspoint.publication;

export namespace crosspoint::publication
{
// A receipt identifies a successful profiles.json commit and which settings
// the attached editor edited. Neither registrations nor script grants travel
// on the bus. The resident reads the actual values from the matching file.
QByteArray receipt(const QJsonObject &before, const QJsonObject &after, const QJsonArray &moves = {});
QJsonObject append(const QJsonObject &pending, const QByteArray &receipt);
bool matches(const QJsonObject &pending, const QJsonObject &index);

QJsonObject routingFields(const QJsonObject &index);
QJsonObject access(const QJsonObject &index);
QJsonObject restrictAccess(const QJsonObject &prior, const QJsonObject &index, QJsonObject *retired = nullptr);
QJsonObject reviewed(const QJsonObject &routing, const QJsonObject &prior,
                     const QJsonObject &index, const QJsonObject &pending, const QJsonObject &retired = {});
}
