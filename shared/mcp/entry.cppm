module;
#include <QString>
class QCoreApplication;

export module reliquary.mcp_entry;

export namespace reliquary::mcp {
struct Options {
    QString directory;
    bool readOnly;
};
Options options(const QCoreApplication &app);
// Existing desktop --mcp registrations keep their pipes and PID.
int forward(char **argv, int option, const char *executable);
}
