module;
#include <QCoreApplication>
#include <QLibrary>
#include <stdexcept>

module reliquary.sibling;

namespace reliquary {
QFunctionPointer sibling(const QString &filename, const char *symbol)
{
    QLibrary library(QCoreApplication::applicationDirPath() + '/' + filename);
    library.setLoadHints(QLibrary::PreventUnloadHint);
    const auto factory = library.resolve(symbol);
    if (!factory)
        throw std::runtime_error(("Cannot load " + filename + ". Rebuild and restart the connection.").toStdString());
    return factory;
}
}
