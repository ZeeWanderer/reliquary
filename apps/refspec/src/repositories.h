#pragma once
#include <QFutureWatcher>
#include <QObject>
#include <QUrl>
#include <QVariant>
#include <stop_token>

class Repositories final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(bool scanning READ scanning NOTIFY progress)
    Q_PROPERTY(QString message READ message NOTIFY progress)
public:
    Repositories();
    ~Repositories() override;
    void restore();
    void opened(const QString &path, bool newTab);
    QVariantList entries() const { return rows; }
    bool scanning() const { return running; }
    QString message() const { return report; }
    Q_INVOKABLE void pin(const QString &path);
    Q_INVOKABLE void group(const QString &path,const QString &name);
    Q_INVOKABLE void forget(const QString &path);
    Q_INVOKABLE void refresh(const QString &path);
    Q_INVOKABLE void scan(const QUrl &folder);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearMessage();

signals:
    void changed();
    void progress();

private:
    void save();
    int find(const QString &path) const;
    int append(const QStringList &paths);
    QVariantList rows;
    bool persistent = false;
    bool running = false;
    bool inspecting = false;
    QString report;
    std::stop_source stop;
    QFutureWatcher<QPair<QStringList,QString>> watcher;
};
