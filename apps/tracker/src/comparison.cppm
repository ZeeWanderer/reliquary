module;
#include <QJsonObject>
#include <QJsonArray>
#include <QHash>
#include <QSet>
#include <QRegularExpression>
#include <QVariant>
#include <algorithm>
export module tracker.comparison;
import tracker.store;

export namespace tracker {
struct Offer {
    int row = -1;
    Card change;
    QVariantMap description;
};
QJsonArray parseExport(const QJsonObject &data);
QList<Offer> compareAccount(const QList<Record> &rows, const QJsonArray &entries);
}
