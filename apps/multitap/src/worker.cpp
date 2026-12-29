#include <QCommandLineParser>
#include <QCoreApplication>
#include <cstdlib>
#include <unistd.h>
import multitap.steam;
import multitap.gamepad;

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
#ifdef MULTITAP_LIVE_PAD
    if (argc == 3) {
        using multitap::pad::Worker;
        const QByteArrayView mode(argv[1]);
        if (mode == "--check-pads" || mode == "--live-pad" || mode == "--first-pad") {
            const auto id = QByteArrayView(argv[2]).toUInt();
            if (!id || id > 0xffffff) return 2;
            return multitap::runLivePad(mode == "--check-pads" ? Worker::Check :
                                        mode == "--live-pad" ? Worker::Virtual : Worker::First, id);
        }
    }
#endif
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({"demo", "Use a disconnected sample session."});
    parser.addOption({"guests", "Initial demo guests.", "count", "6"});
    parser.addOption({"desktop-demo", "Simulate a non-Steam game."});
    parser.addOption({"check", "Check client access without inviting or sharing."});
    parser.addOption({"auto-group", "Prepare a Remote Play group when a game is detected."});
    parser.process(app);
    bool ok;
    int guests = parser.value("guests").toInt(&ok);
    if (!ok || guests < 0 || guests > 768) return 2;
    const bool demo = parser.isSet("demo") || parser.isSet("desktop-demo") || parser.isSet("guests");
    return multitap::run(demo, guests, parser.isSet("check"), parser.isSet("desktop-demo"),
                         parser.isSet("auto-group"));
}
