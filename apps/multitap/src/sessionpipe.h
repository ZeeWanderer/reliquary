#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>

// All operations on the child and its pipes run on the session event loop.
// The GUI acknowledges one bounded delivery before the next can be posted.
class SessionPipe final : public QProcess
{
    Q_OBJECT
  public:
    SessionPipe();
    void launch(const QString &path, const QStringList &arguments);
    void acknowledge();
    void shutdown();

  signals:
    void frames(const QList<QJsonObject> &messages);
    void stopped(bool startupError);

  private:
    void drain();
    void reject();
    QJsonArray directory;
    QString account;
    int total = 0;
    bool waiting = false, ended = false, retired = false, rejected = false;
};
