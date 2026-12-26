module;
#include <QByteArray>
#include <QColor>
#include <QString>
#include <QVariantMap>

export module reliquary.finish;

export namespace reliquary::finish {
constexpr int byteLimit = 64*1024;
struct Field {
    enum Type { Ink, Amount } type;
    double minimum = 0;
    double maximum = 1;
};
struct Definition {
    QString application;
    QStringList bases;
    QMap<QString, Field> fields;
};

// A saved choice is a built-in ID or the normalized document itself.
// A rejected document returns only a diagnostic, never a partial candidate.
QVariantMap decode(const QByteArray &bytes, const Definition &definition);
double lightContrast(QColor ink, QColor support, QColor backing);
double contrast(QColor ink, QColor support, QColor backing);
}
