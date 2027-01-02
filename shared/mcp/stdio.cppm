module;
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <functional>

export module reliquary.stdio;

export namespace reliquary::mcp {
struct Reply {
    QJsonObject data;
    QByteArray png;
    bool failed = false;
};

struct Server {
    QString name;
    QString instructions;
    int maxLine;
    std::function<QJsonArray()> list;
    std::function<Reply(const QString &, const QJsonObject &)> call;
};

// One session per pair of pipes. Returns on EOF or transport failure.
int serve(const Server &server);
int serveTools(const Server &server);
}
