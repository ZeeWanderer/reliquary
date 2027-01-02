#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <functional>

namespace
{
// A game posts one bounded JSON snapshot. No pipelining, streaming, remote
// connections, compression, response data or request logs.
using Receive = std::function<bool(const QJsonObject &)>;
constexpr int headerLimit = 8192;
constexpr int bodyLimit = 65536;
void readReport(QTcpSocket *client, const Receive &receive, bool &continued)
{
    const auto bytes = client->peek(headerLimit + bodyLimit);
    const auto end = bytes.indexOf("\r\n\r\n");
    if (end < 0 && bytes.size() < headerLimit)
        return;
    const auto finish = [&](const QByteArray &status) {
        client->write("HTTP/1.1 " + status + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        client->disconnectFromHost();
    };
    if (end < 0 || end >= headerLimit)
        return finish("400 Bad Request");
    auto headers = bytes.left(end).split('\n');
    const auto request = headers.takeFirst().trimmed();
    if (request != "POST / HTTP/1.1" && request != "POST / HTTP/1.0")
        return finish("400 Bad Request");
    int size = -1;
    bool expect = false;
    for (const auto &header : headers) {
        const auto colon = header.indexOf(':');
        const auto name = header.left(colon).trimmed().toLower();
        if (colon < 1 || name == "transfer-encoding")
            return finish("400 Bad Request");
        if (name == "expect") {
            if (header.mid(colon + 1).trimmed().toLower() != "100-continue")
                return finish("417 Expectation Failed");
            expect = true;
        }
        if (name == "content-length") {
            if (size != -1)
                return finish("400 Bad Request");
            size = header.mid(colon + 1).trimmed().toInt();
            if (size < 2 || size > bodyLimit)
                return finish("400 Bad Request");
        }
    }
    if (size < 0 || bytes.size() > end + 4 + size)
        return finish("400 Bad Request");
    if (bytes.size() < end + 4 + size) {
        if (expect && !continued) {
            client->write("HTTP/1.1 100 Continue\r\n\r\n");
            continued = true;
        }
        return;
    }
    client->readAll();
    const auto json = QJsonDocument::fromJson(bytes.mid(end + 4));
    if (!json.isObject() || !receive(json.object()))
        return finish("400 Bad Request");
    finish("200 OK");
}
} // namespace

extern "C" Q_DECL_EXPORT QObject *crosspointFeedV1(quint16 port, const Receive &receive)
{
    auto *server = new QTcpServer;
    server->setProxy(QNetworkProxy::NoProxy);
    server->setMaxPendingConnections(8);
    if (!server->listen(QHostAddress::LocalHost, port)) {
        delete server;
        return nullptr;
    }
    QObject::connect(server, &QTcpServer::newConnection, server, [server, receive] {
        while (auto *client = server->nextPendingConnection()) {
            if (server->children().size() > 10) {
                client->abort();
                client->deleteLater();
                continue;
            }
            client->setReadBufferSize(headerLimit + bodyLimit);
            QObject::connect(client, &QTcpSocket::disconnected, client, &QObject::deleteLater);
            QTimer::singleShot(2000, client, &QTcpSocket::abort);
            QObject::connect(client, &QTcpSocket::readyRead, client, [client, receive, continued = false]() mutable {
                if (client->state() == QAbstractSocket::ConnectedState)
                    readReport(client, receive, continued);
            });
        }
    });
    return server;
}
