module;
#include <QString>

export module reliquary.sibling;

export namespace reliquary {
// Only call with a build-time target filename and a versioned factory symbol.
QFunctionPointer sibling(const QString &filename, const char *symbol);
}
