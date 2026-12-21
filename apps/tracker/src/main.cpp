#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonObject>
#include <QTextStream>
#include <cstdio>
#include <stdexcept>
#include <unistd.h>
import tracker.commandline;
import tracker.store;
import tracker.mcp;

namespace {
bool headless(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        const QByteArrayView arg(argv[i]);
        if (arg == "--") break;
        if (arg == "--root" || arg == "--capture") ++i;
        if (arg == "--mcp" || arg == "--check" || arg == "-h" ||
            arg == "--help" || arg == "--help-all") return true;
    }
    return false;
}
}

int main(int argc, char **argv)
{
    // Replace the process before Qt consumes platform arguments or activation tokens.
    // Only a desktop launch needs the Qt Quick stack.
    if (!headless(argc, argv)) {
        const auto self = QFile::symLinkTarget("/proc/self/exe");
        if (self.isEmpty()) {
            qCritical("Cannot locate Tracker's executable.");
            return 1;
        }
        const auto desktop = QFile::encodeName(QFileInfo(self).dir().filePath(TRACKER_DESKTOP));
        execv(desktop.constData(), argv);
        std::perror(desktop.constData());
        return 1;
    }

    QCoreApplication app(argc,argv);
    app.setOrganizationName("tracker");
    app.setApplicationName("tracker");
    try {
        CommandLine parser(app);
        const auto root = parser.catalogue();
        if (parser.isSet("mcp"))
            return tracker::mcp::serve(root,parser.isSet("read-only"));
        tracker::Store store(root,tracker::Store::Mode::Existing);
        QStringList errors;
        const auto rows = store.load(errors);
        QHash<QString,int> counts;
        for (const auto &record : rows) ++counts[record.card["kind"].toString()];
        QTextStream out(stdout);
        out << rows.size() << " cards, " << errors.size() << " errors." << Qt::endl;
        for (const auto &kind : tracker::kinds) out << kind << " " << counts.value(kind) << Qt::endl;
        for (const auto &error : errors) QTextStream(stderr) << error << Qt::endl;
        return errors.isEmpty() ? 0 : 1;
    } catch (const std::exception &e) {
        qCritical("%s",e.what());
        return 1;
    }
}
