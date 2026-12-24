module;
#include <QProcessEnvironment>
export module reliquary.git;

export namespace reliquary::git {
// Do not let the launching shell silently select a different repository.
QProcessEnvironment environment(bool network = false);
}
