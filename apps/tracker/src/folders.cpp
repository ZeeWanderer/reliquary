module;
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QUuid>
module tracker.store;

namespace tracker {
namespace {
QString id(const QJsonValue &value)
{
    const auto key = value.toString();
    const QUuid uuid(key);
    if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces)!=key)
        fail("Invalid ID in folders.json.");
    return key;
}
}

void Folders::validate() const
{
    QSet<QString> folders, filed;
    for (const auto item : items) {
        const auto folder = item.toObject();
        const auto key = id(folder["id"]);
        const auto orders = folder["orders"].toArray();
        const auto current = folder["order"].toInt(-1);
        const auto title = folder["title"].toString().trimmed();
        static const QStringList stocks{"Manila","Primrose","Sage","Sky"};
        if (folders.contains(key) || title.isEmpty() || title.size()>100 ||
            !stocks.contains(folder["stock"].toString()) || current<0 || current>=orders.size())
            fail("Check the folder name, color and selected order in folders.json.");
        folders.insert(key);
        QSet<QString> members, names;
        for (const auto entry : orders) {
            const auto order = entry.toObject();
            const auto name = order["name"].toString().trimmed().toCaseFolded();
            const auto ids = order["ids"].toArray();
            if (name.isEmpty() || name.size()>60 || names.contains(name) || ids.size()<2)
                fail("Each order needs a distinct name and at least two cards.");
            names.insert(name);
            QSet<QString> seen;
            for (const auto value : ids) seen.insert(id(value));
            if (seen.size()!=ids.size() || (!members.isEmpty() && members!=seen))
                fail("Each order must contain the same cards exactly once.");
            members = seen;
        }
        if (filed.intersects(members)) fail("A card can only be in one folder.");
        filed.unite(members);
    }
}
}
