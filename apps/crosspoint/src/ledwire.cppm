module;
#include <QByteArray>
#include <QMap>

export module crosspoint.ledwire;
export import crosspoint.gamestate;

export namespace crosspoint::led
{
// A connection owns its registration, saved keys and current override layer.
// The server publishes a layer only after a complete, validated batch.
class Client
{
public:
    QByteArray receive(const QByteArray &message, bool focused = true, const QByteArray &resume = {});
    QByteArray binding() const { return instance + integration; }
    void clearColors() { layer = {}; saved.clear(); }
    bool active() const { return !instance.isEmpty(); }
    const game::SdkLights &lights() const { return layer; }

private:
    bool registered = false;
    QByteArray integration, instance;
    game::SdkLights layer;
    QMap<int, QByteArray> saved;
};
}
