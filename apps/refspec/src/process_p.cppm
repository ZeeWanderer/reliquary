module;
#include <QString>
#include <stop_token>

module refspec.git:process_p;
import reliquary.git.command;
import :command_p;

namespace refspec {
struct Objects : reliquary::git::Reader {
    Objects(const QString &path, std::stop_token token)
        : Reader(path,gitProgram(),token) {}
};
}
