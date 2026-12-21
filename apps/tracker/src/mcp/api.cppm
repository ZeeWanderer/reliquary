module;
#include <QString>
class QNetworkAccessManager;

export module tracker.mcp;

export namespace tracker::mcp {
int serve(const QString &root, bool readOnly, QNetworkAccessManager *network = nullptr);
}
