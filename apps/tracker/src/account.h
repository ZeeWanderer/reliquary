#pragma once
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>

class Account final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
public:
    explicit Account(QNetworkAccessManager *provider = nullptr)
        : network(provider ? provider : new QNetworkAccessManager(this)) {}
    QString status() const { return message; }
    bool running() const { return active; }
    bool failed() const { return failure; }
    QVariantList entries() const { return active ? QVariantList{} : rows.toVariantList(); }
    Q_INVOKABLE void compareUser(QString name);
    Q_INVOKABLE void compareFile(QUrl file);
    Q_INVOKABLE void cancel();
signals:
    void changed();
private:
    void fetch();
    void received(const QJsonObject &data);
    void finish(QString error = {});
    QNetworkAccessManager *network;
    QPointer<QNetworkReply> pending;
    QTimer delay;
    QString message, username;
    bool active = false, failure = false, anime = true;
    int page = 1;
    QJsonArray rows;
};
