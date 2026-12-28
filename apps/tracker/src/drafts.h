#pragma once
#include <QObject>
#include <QTimer>
#include <QVariantMap>

// Desktop-only working copies. Each catalogue has its own private state file.
// A demo uses the same in-memory interface without attaching a directory.
class Drafts final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList keys READ keys NOTIFY keysChanged)
public:
    Drafts();
    struct Snapshot {
        QString file;
        QStringList order;
        QHash<QString,QVariantMap> entries;
        QByteArray revision;
    };
    static Snapshot read(const QString &catalogue);
    void install(Snapshot snapshot, bool asynchronous);
    void attach(const QString &catalogue);
    QStringList keys() const { return order; }
    Q_INVOKABLE QString createKey() const;
    Q_INVOKABLE QVariantMap get(const QString &key) const { return entries.value(key); }
    Q_INVOKABLE void put(const QString &key, const QVariantMap &entry);
    Q_INVOKABLE void remove(const QString &key);
    Q_INVOKABLE bool flush();
    quint64 version(const QString &key) const { return versions.value(key); }
    bool inFlight() const { return writing; }
    bool contains(const QString &key) const { return entries.contains(key); }
signals:
    void keysChanged();
    void settled(bool success);
    void edited();
    void warning(const QString &message);
private:
    QString file;
    QStringList order;
    QHash<QString,QVariantMap> entries;
    QTimer timer;
    QByteArray revision;
    QHash<QString,quint64> versions;
    quint64 generation = 0;
    bool async = false;
    bool writing = false;
    bool completed(quint64 submitted, QByteArray digest);
    bool pending = false;
    void schedule();
};
