module;
#include <QHash>
#include <QJsonArray>
#include <QVariantMap>

export module tracker.catalogue;
import tracker.store;

export namespace tracker {
// The row number here indexes the catalogue, independent of the tray's filter.
// Only catalogue membership or release mapping changes require a new index.
class CatalogueIndex {
    struct Key {
        QString title, updated, kind, status, search;
        int rank;
        bool archived, duplicate, review;

        Key(const Card &card, bool shared)
            : title(card["title"].toString()), updated(card["updated"].toString()),
              kind(card["kind"].toString()), status(card["status"].toString()),
              rank(states.indexOf(status)), archived(card["archived"].toBool()),
              duplicate(shared), review(shared || needsReview(card)) {}
    };
    QList<Key> keys;
    QList<int> ordered;
    QString ordering;
    QHash<QString,int> reviewCounts;

public:
    QHash<QString,int> byId;
    QVariantMap counts;
    QVariantMap archivedCounts;
    int total = 0;

    explicit CatalogueIndex(const QList<Record> &rows = {});

    int reviews(const QString &kind) const { return reviewCounts.value(kind); }
    bool duplicate(int source) const { return keys.at(source).duplicate; }

    bool before(int a, int b) const;

    const QList<int> &sorted(const QString &order);

    // Progress, metadata and ordinary edits keep the same release IDs.
    void update(int source, const Card &card);

    bool accepts(int source, const Card &card, const QString &kind, const QString &status, const CardQuery &query);
};
}
