module;
#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>
#include <atomic>
#include <memory>
export module tracker.providers;
import tracker.store;

export namespace tracker {
struct Request { QUrl url; QByteArray body; };

inline const QString mediaFields = "id type format episodes chapters title {english romaji native} synonyms";

QString keyPath();
QString tmdbKey();
Request accountPage(const QString &name,bool anime,int page);
QJsonArray accountEntries(const Card &collection,bool anime);
Request metadataRequest(const Card &card, const QString &key);
QList<QList<Record>> releaseBatches(const QList<Record> &rows);
Request batchRequest(const QList<Record> &batch, const QString &key);
Card applyMetadata(Card card, const QJsonObject &reply);

struct RefreshResult {
    int checked = 0;
    QList<Record> saved;
    QStringList failures;
};

RefreshResult commitRefresh(const Store &store,const QList<Record> &batch,const QByteArray &bytes,
                            const std::shared_ptr<std::atomic_bool> &cancel);
}
