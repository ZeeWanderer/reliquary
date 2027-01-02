module;
#include <QByteArray>
#include <QJsonObject>
#include <QJsonArray>
#include <QList>
#include <QStringList>
#include <stop_token>
export module tracker.store;
export import tracker.domain;

export namespace tracker {
struct Record {
    Card card;
    QByteArray revision;
};
struct Folders {
    QJsonArray items;
    QByteArray revision;
    void validate() const;
};
class Store {
public:
    enum class Mode { Initialize, Existing };
    explicit Store(QString directory, Mode mode = Mode::Initialize);
    static QString defaultRoot();
    bool created() const { return initialized; }
    QString path() const { return root; }
    QList<Record> load(QStringList &issues, const QList<Record> &previous = {}, std::stop_token stop = {}) const;
    QList<Record> selected(const QStringList &ids, QStringList &issues) const;
    Folders folders() const;
    void saveFolders(Folders &folders) const;
    Record save(Card card, const QByteArray &expected = {}, int lockTimeoutMs = 2000,
                const QList<Record> *candidates=nullptr, std::stop_token stop={}) const;
private:
    QString root;
    bool initialized = false;
};
}
