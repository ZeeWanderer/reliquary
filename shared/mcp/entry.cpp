module;
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <stdexcept>
#include <unistd.h>

module reliquary.mcp_entry;

namespace reliquary::mcp {
Options options(const QCoreApplication &app)
{
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({"read-only", "Expose only read tools."});
    parser.addOption({"root", "Use this catalogue directory.", "path"});
    parser.addPositionalArgument("directory", "Existing catalogue.", "[directory]");
    parser.process(app);

    auto roots = parser.values("root") + parser.positionalArguments();
    if (roots.size() > 1 || (!roots.isEmpty() && roots.first().isEmpty()))
        throw std::invalid_argument("Specify a single nonempty catalogue directory.");
    return {roots.value(0), parser.isSet("read-only")};
}

int forward(char **argv, int option, const char *executable)
{
    const auto self = QFile::symLinkTarget("/proc/self/exe");
    if (self.isEmpty()) {
        qCritical("Cannot locate %s beside the desktop executable.", executable);
        return 1;
    }
    auto server = QFile::encodeName(QFileInfo(self).path() + '/' + executable);
    // Remove just the switch, preserving any preceding options and their order.
    for (int i = option; i > 1; --i) argv[i] = argv[i-1];
    argv[1] = server.data();
    ::execv(argv[1], argv + 1);
    qCritical("Could not launch %s: %s", server.constData(), qPrintable(qt_error_string()));
    return 1;
}
}
