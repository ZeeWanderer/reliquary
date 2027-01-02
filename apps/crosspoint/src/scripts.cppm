module;
#include <QJsonObject>
#include <QMap>
#include <QVariantList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <optional>

export module crosspoint.scripts;
import crosspoint.assignments;
export namespace crosspoint::scripts
{
inline constexpr qsizetype maxSource = 128 * 1024;
struct Book {
    QString revision;
    QJsonObject links, entries, access;
    bool operator==(const Book &) const = default;
};
struct Library {
    QString id;
    QJsonObject entries;
    bool operator==(const Library &) const = default;
};
struct Program {
    QString id, name, source;
    QStringList controls;
    bool mouse = false;
    int outputs = 0;
    QMap<QString, actions::Macro> macros;
    QString accessRevision;
    bool operator==(const Program &) const = default;
};
enum Permission { Keys = 1, Buttons = 2, Wheel = 4, Motion = 8 };
inline constexpr int allOutputs = Keys | Buttons | Wheel | Motion;
int requiredOutputs(const actions::Macro &macro);
// Opaque identity for comparing a saved grant with a worker report. Never authorizes input.
QString accessRevision(const QString &profile, const QString &unit, const QJsonObject &grant);
Library library(const QString &root, const QJsonObject &index, const QString &profile);
QVariantList choices(const Library &library);
QString authorize(Book &book, const QString &profile, const QString &unit, const QString &id,
                  const QStringList &controls, bool mouse, int outputs,
                  const Library &bank = {}, const QStringList &selection = {});
bool approved(const Book &book, const QString &profile, const QString &unit,
              const QStringList &controls, bool mouse, const Library &bank = {});
Program program(const QString &root, const QJsonObject &index, const QString &profile,
                const QString &unit, const QStringList &controls, bool mouse);
bool validSource(const QString &text);
std::optional<Book> read(const QString &root, const QJsonObject &index);
QString edit(Book &draft, const QString &profile, const QString &operation, QString &id,
             const QString &name, const QString &source, bool reviewed);
void apply(QJsonObject &index, const Book &next);
bool publish(const QString &root, const QJsonObject &disk, const Book &before, const Book &next);
std::optional<QString> loadFile(const QUrl &file);
bool exportFile(const QUrl &file, const QString &text);
}
