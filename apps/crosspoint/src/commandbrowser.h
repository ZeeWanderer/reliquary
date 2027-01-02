#pragma once
#include <QJsonObject>
#include <QObject>
#include <QUrl>
#include <QVariant>
#include <memory>

class Desk;

class CommandBrowser final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy MEMBER busy NOTIFY changed)
    Q_PROPERTY(QString message MEMBER message NOTIFY changed)
    Q_PROPERTY(QVariantList titles MEMBER titles NOTIFY resultsChanged)
    Q_PROPERTY(int choice MEMBER choice NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList rows MEMBER rows NOTIFY selectionChanged)
    Q_PROPERTY(int unbound MEMBER unbound NOTIFY selectionChanged)
    Q_PROPERTY(QString application MEMBER application NOTIFY resultsChanged)
public:
    explicit CommandBrowser(Desk *editor);
    Q_INVOKABLE void start(int profile);
    Q_INVOKABLE void openFile(const QUrl &file);
    Q_INVOKABLE void download();
    Q_INVOKABLE void select(int index);
    Q_INVOKABLE void apply(int profile, bool detach);
    Q_INVOKABLE void cancel();
signals:
    void changed();
    void resultsChanged();
    void selectionChanged();
    void applied();
private:
    void clearResults();
    void load(const QString &path);
    bool current(int profile) const;
    void publish(int profile, const QString &revision, const QJsonObject &book);
    void status(const QString &text, bool working = false);
    struct Data;
    std::shared_ptr<Data> data;
    Desk *desk;
    QString application, original, profileName, message;
    QVariantList titles, rows;
    int choice = -1, unbound = 0;
    bool busy = false;
};
