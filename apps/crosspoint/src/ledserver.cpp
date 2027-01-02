#include <QElapsedTimer>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QSet>
#include <QTimer>
#include <QWebSocket>
#include <QWebSocketServer>
#include <functional>
#include <memory>
#include <utility>

import crosspoint.ledwire;

namespace
{
using Receive = std::function<void(const crosspoint::game::SdkLights &)>;

// The SDK supplies no proof of process identity. Only expose a lighting
// sink, for one local peer, while the foreground grant is in force.
class Listener final : public QWebSocketServer
{
public:
    Listener(Receive callback, QByteArray &binding)
        : QWebSocketServer(QStringLiteral("Crosspoint"), NonSecureMode), receive(std::move(callback)), resume(binding)
    {
        setSupportedSubprotocols({QStringLiteral("protobuf")});
        setProxy(QNetworkProxy::NoProxy);
        setHandshakeTimeout(2500);
        setMaxPendingConnections(2);
        connect(this, &QWebSocketServer::newConnection, this, [this] {
            while (auto *socket = nextPendingConnection())
                accept(socket);
        });
    }

    ~Listener() override
    {
        for (auto *socket : std::as_const(peers)) {
            socket->disconnect(this);
            socket->abort();
        }
    }

    void focus(bool enabled)
    {
        focused = enabled;
        ++generation;
        published = {};
    }

private:
    bool focused = false;
    quint64 generation = 0;
    Receive receive;
    QByteArray &resume;
    QSet<QWebSocket *> peers;
    QWebSocket *owner = nullptr;
    crosspoint::game::SdkLights published;

    void publish(const crosspoint::game::SdkLights &next)
    {
        if (published == next)
            return;
        published = next;
        receive(published);
    }

    void accept(QWebSocket *socket)
    {
        socket->setParent(this);
        if (peers.size() >= 3 || !socket->peerAddress().isLoopback() || !socket->origin().isEmpty()
            || socket->requestUrl().path() != "/" || socket->requestUrl().hasQuery() || socket->subprotocol() != "protobuf") {
            socket->abort();
            socket->deleteLater();
            return;
        }
        peers.insert(socket);
        socket->setMaxAllowedIncomingFrameSize(65536);
        socket->setMaxAllowedIncomingMessageSize(65536);
        socket->setReadBufferSize(131072);
        connect(socket, &QWebSocket::disconnected, this, [this, socket] {
            socket->deleteLater();
            peers.remove(socket);
            if (socket == owner) {
                owner = nullptr;
                publish({});
            }
        });
        connect(socket, &QWebSocket::textMessageReceived, socket, &QWebSocket::abort);
        QTimer::singleShot(3000, socket, [this, socket] {
            if (socket != owner)
                socket->abort();
        });
        QElapsedTimer clock;
        clock.start();
        connect(socket, &QWebSocket::binaryMessageReceived, this,
                [this, socket, client = crosspoint::led::Client{}, count = 0, window = clock, epoch = generation]
                (const QByteArray &message) mutable {
            if (window.elapsed() >= 1000) {
                count = 0;
                window.restart();
            }
            if (++count > 240 || socket->bytesToWrite() > 65536) {
                socket->abort();
                return;
            }
            const bool wasActive = client.active();
            if (epoch != generation) {
                client.clearColors();
                epoch = generation;
            }
            const auto reply = client.receive(message, focused, owner ? QByteArray{} : resume);
            if (reply.isEmpty()) {
                socket->abort();
                return;
            }
            if (!wasActive && client.active()) {
                // The last successful initialization takes control. A failed
                // handshake must leave the current client and frame intact.
                resume = client.binding();
                if (auto *previous = std::exchange(owner, socket))
                    previous->abort();
            }
            if (socket == owner) {
                if (!client.active())
                    resume.clear();
                publish(client.lights());
            }
            socket->sendBinaryMessage(reply);
            if (wasActive && !client.active()) {
                // Let the runtime finish LogiLedShutdown and close its own
                // transport. A simultaneous close can stall it under Wine.
                owner = nullptr;
                QTimer::singleShot(2500, socket, [this, socket] {
                    if (socket != owner)
                        socket->abort();
                });
            }
        });
    }
};
}

extern "C" Q_DECL_EXPORT QObject *crosspointLedV2(quint16 port, const Receive &receive,
                                                std::function<void(bool)> &focus, QByteArray &resume)
{
    auto server = std::make_unique<Listener>(receive, resume);
    if (!server->listen(QHostAddress::LocalHost, port))
        return nullptr;
    focus = [listener = server.get()](bool enabled) { listener->focus(enabled); };
    return server.release();
}
