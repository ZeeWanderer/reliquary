module;
#include <QByteArray>
#include <QString>

export module reliquary.git.metadata;

export namespace reliquary::git {
enum class Kind { Missing, Regular, Directory, Link, Other };
struct Metadata {
    Kind kind = Kind::Missing;
    qint64 size = 0;
    QByteArray stamp;
};

// Inspect the entry itself. Only absence has an empty stamp.
Metadata metadata(const QString &root, const QByteArray &path);
QByteArray stamp(const QString &root, const QByteArray &path);
QString interrupted(const QString &gitDir);
}
