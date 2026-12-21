#pragma once
#include <QObject>
#include <QUrl>
#include <QVariantMap>

class GitPanel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap details READ details NOTIFY changed)
    Q_PROPERTY(QString activity READ activity NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
  public:
    void attach(const QString &directory, bool fresh);
    QVariantMap details() const { return data; }
    QString activity() const { return running; }
    QString message() const { return feedback; }
    bool failed() const { return error; }
    Q_INVOKABLE QString localPath(const QUrl &url) const { return url.toLocalFile(); }
    Q_INVOKABLE void inspect();
    Q_INVOKABLE void initialize();
    Q_INVOKABLE void commit(const QString &title);
    Q_INVOKABLE void addOrigin(const QString &address);
    Q_INVOKABLE void push();
    Q_INVOKABLE void clone(const QString &address, const QString &path);
    Q_INVOKABLE void create(const QString &path);
    Q_INVOKABLE void open(const QString &path);
  signals:
    void changed();
    void completed();
    void openRequested(const QString &path);
    void warning(const QString &message);

  private:
    struct Task;
    void start(const Task &task);
    QVariantMap data;
    QString root, running, feedback;
    QByteArray snapshot;
    bool error = false;
    quint64 generation = 0;
};
