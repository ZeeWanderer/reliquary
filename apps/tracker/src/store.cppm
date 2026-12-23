module;
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QStringList>
export module tracker.store;
export import tracker.domain;

export namespace tracker {
struct Record {
    Card card;
    QByteArray revision;
};
class Store {
public:
    enum class Mode { Initialize, Existing };
    explicit Store(QString directory, Mode mode = Mode::Initialize);
    static QString defaultRoot();
    bool created() const { return initialized; }
    QString path() const { return root; }
    QList<Record> load(QStringList &issues, const QList<Record> &previous = {}) const;
    Record save(Card card, const QByteArray &expected = {}, int lockTimeoutMs = 2000) const;
private:
    QString root;
    bool initialized = false;
};
}
