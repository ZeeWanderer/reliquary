module;
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <stop_token>

export module crosspoint.commandimport;

export namespace crosspoint::commandimport
{
constexpr int maxBytes = 8 * 1024 * 1024;
struct Candidate {
    QString title, source;
    QStringList steam;
    bool match = false;
    QJsonObject book;
    QVariantList warnings;
};
struct Results {
    QList<Candidate> games;
    QString error;
};
Results parse(const QByteArray &bytes, const QString &application, std::stop_token stop = {});
Results file(const QString &path, const QString &application, std::stop_token stop = {});
QString resource(const QByteArray &index);
}
