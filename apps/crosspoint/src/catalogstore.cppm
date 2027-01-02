module;
#include <QJsonObject>
#include <QString>
#include <QVariantMap>
#include <QUrl>

export module crosspoint.catalogstore;

export namespace crosspoint::catalog
{
struct Library {
    QJsonObject data;
    QString error;
};

// Only the library view needs this data. An absent file is an empty library.
Library load(const QString &directory);
QString save(const QString &directory, const QJsonObject &before, const QJsonObject &after);
struct ProgramSelection {
    QString key, error;
    bool existing = false;
};

// The canonical local path identifies a program. Its optional window ID
// is independent and only enters a profile through the profile picker.
QString programKey(const QString &path);
bool programAvailable(const QString &path);
ProgramSelection addProgram(QJsonObject &data, const QUrl &selection, qint64 now, const QString &replace = {});
QString key(const QVariantMap &item);
bool reconcile(QJsonObject &data, const QVariantList &scan, qint64 now);
QString edit(QJsonObject &data, const QString &key, const QString &action, const QString &value = {});
}
