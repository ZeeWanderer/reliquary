module;
#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <functional>
#include <memory>

export module crosspoint.feed;
import crosspoint.gamestate;

export namespace crosspoint::game
{
class Feed
{
public:
    explicit Feed(std::function<void()> notify, quint16 sdkPort = 9010);
    void select(const QJsonObject &link, bool keyboardLive, bool unlocked, int reloadLimit = 0);
    QString source() const { return selected; }
    const Report &match() const { return current; }
    QString status() const;

private:
    QString openSdk();
    std::function<void()> changed;
    QJsonObject registration;
    quint16 sdkPort;
    QByteArray resume;
    std::unique_ptr<QObject> nativeServer, sdkServer;
    std::function<void(bool)> focus;
    QTimer expiry;
    qint64 latest = 0;
    int reloadThreshold = 0;
    Report current;
    QString selected;
    QString title;
    QString failure;
};
}
