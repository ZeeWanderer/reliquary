module;
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <stop_token>
#include <functional>

export module reliquary.retrieval;

export namespace reliquary::mcp {
// Transitional machine clients can retain the previous discovery and JSON contract.
bool compatibility();
std::stop_token cancellation();
void setCancellation(std::stop_token token);
void checkCancelled();

// Session-local, disposable projections. Only for pure reads. A missing or
// uncertain source fingerprint bypasses both lookup and publication.
using Fingerprint = std::function<QByteArray()>;
QByteArray fileStamp(const QString &path);
QByteArray directoryStamp(const QString &directory, const QByteArray &suffix);
QJsonObject cachedRead(const QString &scope,const QJsonObject &arguments,
                       Fingerprint fingerprint,std::function<QJsonObject()> read);

class Query {
public:
    explicit Query(const QString &text);
    // Zero excludes a row. Earlier fields break ties. Quoted source text remains app-owned.
    int rank(const QStringList &fields) const;
    bool empty() const { return phrase.isEmpty(); }
private:
    QString phrase;
    QStringList terms;
};

// The origin includes the app's root, operation and visibility. Bind the entire
// query except its cursor to a snapshot. A token is never an access grant.
class Page {
public:
    Page(const QString &origin, const QJsonObject &arguments, const QByteArray &snapshot,
         const QString &field = "cursor");
    QString after(const QString &key) const;
    QString boundary() const;
    int position() const;
    int start(const QJsonArray &rows, const QString &key) const;
    QJsonObject slice(const QJsonArray &rows, const QString &key, int limit,
                      const QString &collection, int budget = 9000) const;
private:
    QByteArray scope;
    QString cursor;
};
QJsonObject cursorSchema();
}
