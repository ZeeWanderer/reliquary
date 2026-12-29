module;
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDeadlineTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QThread>
#include <cstdio>
#include <cmath>
#include <string_view>

module multitap.control;
import multitap.gamepad;
import multitap.setup;

namespace multitap::control
{
bool isClient(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--guests" || arg == "--capture" || arg == "-platform") ++i;
        else if (!arg.starts_with('-') || arg == "--start" || arg == "--help" || arg == "-h") return true;
    }
    return false;
}

QString validate(const QStringList &words, bool demo)
{
    const auto action = words.value(0);
    const auto target = words.value(1);
    const auto n = words.size();
    if (!demo && action == "order") {
        auto slot = [&words](int index) {
            const auto value = words.at(index).toUInt();
            return value >= 1 && value <= pad::limit;
        };
        if (n == 1 || (n == 2 && target == "undo") ||
            (n == 3 && target == "first" && slot(2)) ||
            (n == 4 && target == "move" && slot(2) && slot(3))) return {};
    }
    if (!demo && n == 2 && action == "handoff" &&
        (target == "off" || (target.toUInt() >= 2 && target.toUInt() <= pad::limit))) return {};
    if (n == 1 && (action == "status" || action == "show" || action == "retry" ||
                   action == "panel" || action == "end" || action == "quit")) return {};
    if ((action == "share" || action == "test-pads") && n == 2 && (target == "on" || target == "off")) return {};
    if (action == "share" && !demo && n == 2 &&
        (target == "live" || target == "attach" || target == "next" || target == "next-live")) return {};
    if (action == "pad" && demo && !target.isEmpty()) {
        if (n == 4 && (words[3] == "on" || words[3] == "off"))
            for (auto button : pad::buttons)
                if (words[2] == button) return {};
        if (n == 5 && (words[2] == pad::sticks[0] || words[2] == pad::sticks[1])) {
            auto axis = [](const QString &s) {
                bool ok = false;
                const auto v = s.toDouble(&ok);
                return ok && std::isfinite(v) && v >= -1 && v <= 1;
            };
            if (axis(words[3]) && axis(words[4])) return {};
        }
    }
    if (action == "invite" || action == "join" || action == "guest") {
        if (!demo) return "Simulated guests require --demo.";
        if (action == "guest" && n == 1) return {};
        if (action == "invite" && n == 2 && target.toUInt() >= 1 && target.toUInt() <= 768) return {};
        if (action == "join" && n == 2 && !target.isEmpty()) return {};
    }
    if (n == 2 && action == "remove" && !target.isEmpty()) return {};
    if (n == 4 && action == "input" && !target.isEmpty() &&
        (words[2] == "gamepad" || words[2] == "keyboard" || words[2] == "mouse") &&
        (words[3] == "on" || words[3] == "off")) return {};
    return "Invalid command. Run multitap --help.";
}

static int output(const QJsonObject &obj)
{
    std::puts(QJsonDocument(obj).toJson(QJsonDocument::Compact).constData());
    return obj.value("ok").toBool() ? 0 : 1;
}

static int fail(const QString &error)
{
    return output({{"ok", false}, {"error", error}});
}

// These two commands inspect the installed pair without contacting a
// running window or starting Steam. Only "option" discloses a local path.
static int launcher(const QStringList &words)
{
    const auto path = setup::launchPath();
    const auto option = setup::option(path);
    if (option.isEmpty()) return fail(setup::problem("Adapter"));
    const bool copy = words.size() == 2 && words[1] == "option";
    if (!copy && (words.value(1) != "check" || words.size() > 3 ||
                  (words.size() == 3 && words[2].isEmpty())))
        return fail("Use launcher option or launcher check [PROTON_DIR].");

    QProcess process;
    process.start(path, QStringList{"--check"} + words.mid(2));
    if (!process.waitForStarted(3000)) return fail("Couldn’t start the launcher. Check Python 3 and the installation.");
    if (!process.waitForFinished(10000)) {
        process.kill();
        process.waitForFinished();
        return fail("Launcher check timed out.");
    }
    auto report = QJsonDocument::fromJson(process.readAllStandardOutput()).object();
    const auto status = report.value("status").toString();
    if (process.exitStatus() != QProcess::NormalExit || status.isEmpty() ||
        report.value("ok").toBool() != (status == "Ready") ||
        process.exitCode() != (status == "Ready" ? 0 : 1))
        return fail("The launch check failed. Rebuild Multitap.");
    if (status != "Ready") report.insert("error", setup::problem(status));
    else if (copy) report.insert("option", option);
    return output(report);
}

int run(int &argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.setApplicationDescription(
        "Open Multitap without a command. Commands return JSON from the current window.\n"
        "  status | show | retry | panel | end | quit\n"
        "  launcher option         Print the Steam launch option without opening a window\n"
        "  launcher check [DIR]    Check the launcher and optionally a Proton installation\n"
        "  order                   Read Steam gamepad slots in Separate mode\n"
        "  order first N           Swap Steam slot N with slot 1 after reading order\n"
        "  order move N M | order undo\n"
        "  handoff N|off           Give pad N player one via the launch adapter or take back control\n"
        "  input REF gamepad|keyboard|mouse on|off\n"
        "  test-pads on|off        Show controller activity for 15 seconds in status\n"
        "  share on|off            Combine permitted controllers for this session\n"
        "  share live              Try a virtual pad in the running game (experimental)\n"
        "  share attach            Share the first pad in a supported game using GDB (experimental)\n"
        "  share next              Use the next game’s launch adapter within five minutes\n"
        "  share next-live         Also allow a temporary Xbox pad on that launch\n"
        "  --demo pad REF button_a on|off  Simulate a native button\n"
        "  --demo pad REF move|point X Y   Simulate a stick, axes from -1 to 1\n"
        "  remove REF\n"
        "  --demo guest            Add a connected guest\n"
        "  --demo invite NUMBER    Simulate an invitation to friend 1–768\n"
        "  --demo join REF         Accept a simulated invitation\n"
        "Use the current ref from players. Joining replaces the pending ref.");
    parser.addHelpOption();
    parser.addOption({"start", "Start a window if absent, then run the command (default status)."});
    parser.addOption({"demo", "Target a disconnected demo window only."});
    parser.addOption({"guests", "Initial demo guest count on startup.", "count", "6"});
    parser.addOption({"desktop-demo", "Start a demo with a non-Steam game."});
    parser.addOption({"capture", "Save an isolated demo frame without a command.", "png"});
    parser.setOptionsAfterPositionalArgumentsMode(QCommandLineParser::ParseAsOptions);
    auto arguments = app.arguments();
    // Negative stick coordinates are values, never switches.
    const auto pad = arguments.indexOf("pad");
    if (pad > 0) arguments.insert(pad, "--");
    if (!parser.parse(arguments)) return fail(parser.errorText());
    if (parser.isSet("help")) parser.showHelp();
    auto words = parser.positionalArguments();
    if (words.isEmpty()) words << "status";
    const bool start = parser.isSet("start");
    const bool demo = parser.isSet("demo") || parser.isSet("desktop-demo") || parser.isSet("guests");
    bool valid = false;
    const auto guests = parser.value("guests").toUInt(&valid);
    if (!valid || guests > 768 || parser.isSet("capture")) return fail("Invalid startup options.");
    if (words.first() == "launcher" && !demo && !start) return launcher(words);
    if (const auto error = validate(words, demo); !error.isEmpty()) return fail(error);

    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return fail("No desktop session bus.");
    auto owner = [&] { return bus.interface()->serviceOwner(service).value(); };
    auto destination = owner();
    if (destination.isEmpty()) {
        if (!start) return fail("Multitap is not running. Use --start to open it.");
        QStringList args;
        if (demo) args << "--demo" << "--guests" << QString::number(guests);
        if (parser.isSet("desktop-demo")) args << "--desktop-demo";
        QProcess window;
        window.setProgram(app.applicationFilePath());
        window.setArguments(args);
        window.setStandardInputFile(QProcess::nullDevice());
        window.setStandardOutputFile(QProcess::nullDevice());
        window.setStandardErrorFile(QProcess::nullDevice());
        if (!window.startDetached()) return fail("Could not start Multitap.");
        QDeadlineTimer deadline(6000);
        while ((destination = owner()).isEmpty() && !deadline.hasExpired()) QThread::msleep(30);
        if (destination.isEmpty()) return fail("Multitap did not start.");
    }
    // Bind to this owner. Never retry a mutation after a lost reply.
    auto call = [&](const QStringList &command) {
        auto msg = QDBusMessage::createMethodCall(destination, path, service, "Control");
        msg << command << demo;
        QDBusReply<QString> reply = bus.call(msg, QDBus::Block, 6000);
        if (!reply.isValid())
            return QJsonObject{{"ok", false}, {"error", "No reply from this instance. Check its version and status."}};
        return QJsonDocument::fromJson(reply.value().toUtf8()).object();
    };
    if (start || demo) {
        QDeadlineTimer deadline(5000);
        auto state = call({"status"});
        while (state.value("waiting").toBool() && !deadline.hasExpired()) {
            QThread::msleep(40);
            state = call({"status"});
        }
        if (words.first() == "status" || !state.value("ok").toBool()) return output(state);
    }
    return output(call(words));
}
}
