#include "drawer.h"
#include "desktopinstance.h"
#include "account.h"
#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QHash>
#include <QIcon>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <stdexcept>

import reliquary.mcp_entry;
import tracker.commandline;
import tracker.store;

namespace {
int checkCatalogue(int argc, char **argv)
{
    QCoreApplication app(argc,argv);
    app.setOrganizationName("tracker");
    app.setApplicationName("tracker");
    try {
        CommandLine parser(app);
        const auto root = parser.catalogue();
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
}

int main(int argc, char **argv)
{
    bool headless = false;
    for (int i = 1; i < argc; ++i) {
        const QByteArrayView arg(argv[i]);
        if (arg == "--") break;
        if (arg == "--root" || arg == "--capture") ++i;
        else if (arg == "--mcp") return reliquary::mcp::forward(argv, i, TRACKER_MCP);
        else if (arg == "--check" || arg == "-h" || arg == "--help" || arg == "--help-all")
            headless = true;
    }
    if (headless) return checkCatalogue(argc, argv);

    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM") && qEnvironmentVariableIsSet("WAYLAND_DISPLAY"))
        qputenv("QT_QPA_PLATFORM","wayland");
    QGuiApplication app(argc,argv);
    app.setOrganizationName("tracker");
    app.setApplicationName("tracker");
    try {
        CommandLine parser(app);
        DesktopInstance instance;
        if (!parser.isSet("capture")) {
            const auto requested = parser.isSet("root") && !parser.isSet("demo")
                ? QDir(parser.value("root")).absolutePath() : QString{};
            const auto start = instance.start(requested,parser.isSet("demo"));
            if (start != DesktopInstance::Start::Primary)
                return start == DesktopInstance::Start::Forwarded ? 0 : 1;
        }
        const auto root = parser.catalogue();
        QGuiApplication::setApplicationDisplayName("Tracker");
        QGuiApplication::setDesktopFileName("tracker");
        QGuiApplication::setWindowIcon(QIcon(":/tracker.svg"));
        if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND") && QGuiApplication::platformName() == "wayland")
            QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);
        QQuickStyle::setStyle("Basic");
        Drawer drawer(root);
        // Watch before scanning so changes during window construction are observed.
        const bool interactive = !parser.isSet("capture") && !parser.isSet("demo");
        if (interactive) {
            drawer.watch();
            drawer.reload();
        }
        Account account;
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"drawer",QVariant::fromValue(&drawer)},{"account",QVariant::fromValue(&account)},
                                     {"demo",parser.isSet("demo")},{"rememberWindow",interactive}});
        engine.loadFromModule("Tracker.App","Main");
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        if (!window) return 1;
        if (!interactive) drawer.reload();
        instance.attach(window);
        if (parser.isSet("capture")) QTimer::singleShot(650,window,[&] {
            app.exit(window->grabWindow().save(parser.value("capture")) ? 0 : 1);
        });
        return app.exec();
    } catch (const std::exception &e) {
        qCritical("%s",e.what());
        return 1;
    }
}
