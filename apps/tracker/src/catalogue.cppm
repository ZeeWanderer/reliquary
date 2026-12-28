module;
#include <QHash>
#include <QJsonArray>
#include <QVariantMap>

export module tracker.catalogue;
import tracker.store;

export namespace tracker {
// Cover rows have no actionable card index. The reverse map also locates
// a member's cover when the user returns to it from another tab.
struct TrayLayout {
    struct Row {
        int card = -1;
        QString folder;
        bool operator==(const Row &) const = default;
    };
    QList<Row> rows;
    QList<int> positions;
    QVariantMap covers;
};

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
    int compareTitle(const Key &card, const QString &kind, const QString &title) const;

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
    TrayLayout tray(const QList<int> &visible, const QList<int> &positions, const QJsonArray &folders,
                    const QString &text, const QString &status, bool picking, const QString &editing) const;

    // Progress, metadata and ordinary edits keep the same release IDs.
    bool update(int source, const Card &card);

    bool accepts(int source, const Card &card, const QString &kind, const QString &status, const CardQuery &query);
};
}
