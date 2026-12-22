#include <QCommandLineParser>
#include <QCoreApplication>
#include <cstdlib>
#include <unistd.h>
import multitap.steam;

int main(int argc, char **argv)
{
    // Gamescope runs WLR_XWAYLAND as the server executable. Keep synthetic
    // input on XTEST in this display only, preserving each original argument.
    if (qgetenv("MULTITAP_EXPERIMENTAL_HOSTING") == "1" && qgetenv("MULTITAP_XWAYLAND") == "1") {
        unsetenv("LIBEI_SOCKET");
        unsetenv("WLR_XWAYLAND");
        unsetenv("MULTITAP_XWAYLAND");
        char server[] = "Xwayland";
        argv[0] = server;
        execvp(server, argv);
        return 127;
    }

    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({"demo", "Use a disconnected sample session."});
    parser.addOption({"guests", "Initial demo guests.", "count", "6"});
    parser.addOption({"desktop-demo", "Simulate a non-Steam game."});
    parser.addOption({"check", "Check client access without inviting or sharing."});
    parser.process(app);
    bool ok;
    int guests = parser.value("guests").toInt(&ok);
    if (!ok || guests < 0 || guests > 768) return 2;
    const bool demo = parser.isSet("demo") || parser.isSet("desktop-demo") || parser.isSet("guests");
    return multitap::run(demo, guests, parser.isSet("check"), parser.isSet("desktop-demo"));
}
