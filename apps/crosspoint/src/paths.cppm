module;
#include <QStandardPaths>
#include <QString>

export module crosspoint.paths;

export namespace crosspoint
{
QString configDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/crosspoint";
}
}
