#include "drawer.h"
#include "desktopinstance.h"
#include "account.h"
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <stdexcept>
import tracker.commandline;

int main(int argc, char **argv)
{
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM") && qEnvironmentVariableIsSet("WAYLAND_DISPLAY"))
        qputenv("QT_QPA_PLATFORM","wayland");
    QGuiApplication app(argc,argv);
    app.setOrganizationName("tracker");
    app.setApplicationName("tracker");
    try {
        CommandLine parser(app);
        if (parser.isSet("mcp") || parser.isSet("check")) {
            qCritical("Use tracker for headless commands.");
            return 1;
        }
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
