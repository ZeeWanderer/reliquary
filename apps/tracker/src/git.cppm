module;
#include <QByteArray>
#include <QString>
#include <QVariantMap>

export module tracker.git;

export namespace tracker::git {
enum class Action { Inspect, Initialize, Commit, AddOrigin, Push, Clone, Create, Open };

struct Request {
    Action action;
    QString root, argument, destination;
    QByteArray reviewed;
};

struct Report {
    QVariantMap details;
    QByteArray snapshot;
    QString message, opened;
    bool failed = false;
};

// Run on a worker. Only Clone and Push use a network transport.
Report run(const Request &request);
}
