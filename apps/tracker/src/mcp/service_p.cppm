module;
#include "http.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
module tracker.mcp:service_p;
import tracker.store;

namespace tracker::mcp {
using Object = QJsonObject;
using Array = QJsonArray;
inline const QStringList sections{"aliases", "links", "sites", "notes", "parts"};
Array tools(bool readOnly);
struct Service {
    Store store;
    bool readOnly;
    QNetworkAccessManager *network;

    Object invoke(const QString &tool, const Object &args);
    Object mutate(const QList<Record> &rows, const QString &tool, const Object &args);
    Object compareList(const QList<Record> &rows, const Object &args);
    Card refresh(const Card &card);
};
}
