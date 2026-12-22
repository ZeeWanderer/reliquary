#include "panel.h"
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
import reliquary.activation;

int main(int argc, char **argv)
{
    const bool preferWayland =
        !qEnvironmentVariableIsSet("QT_QPA_PLATFORM") && qEnvironmentVariableIsSet("WAYLAND_DISPLAY");
    if (preferWayland) qputenv("QT_QPA_PLATFORM", "wayland");
    QGuiApplication app(argc, argv);
    if (preferWayland) qunsetenv("QT_QPA_PLATFORM");
    Panel::configureUi();
    app.setOrganizationName("Reliquary");
    app.setApplicationName("multitap");
    app.setApplicationDisplayName("Multitap");
    app.setDesktopFileName("multitap");
    app.setWindowIcon(QIcon(":/multitap.svg"));
    QCommandLineParser args;
    args.addHelpOption();
    args.addOption({"demo", "Open a disconnected sample session."});
    args.addOption({"guests", "Initial guest count in the demo.", "number", "6"});
    args.addOption({"desktop-demo", "Use the non-Steam demo."});
    args.addOption({"capture", "Save a demo frame and exit.", "png"});
    args.process(app);
    bool ok = false;
    const int guests = args.value("guests").toInt(&ok);
    const auto capture = args.value("capture");
    const bool demo =
        args.isSet("demo") || args.isSet("desktop-demo") || args.isSet("capture") || args.isSet("guests");
    if (!ok || guests < 0 || guests > 768 || (args.isSet("capture") && capture.isEmpty())) return 2;

    const QString path = "/org/reliquary/Multitap";
    auto bus = QDBusConnection::sessionBus();
    QLockFile lock(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/multitap.lock");
    if (!demo) {
        if (bus.isConnected()) {
            const reliquary::Activation activation{"org.reliquary.Multitap",
                                                   path,
                                                   "org.reliquary.Multitap",
                                                   qEnvironmentVariable("XDG_ACTIVATION_TOKEN"),
                                                   {}};
            const auto result = activation.claim(3000);
            if (result != reliquary::Start::Primary) return result == reliquary::Start::Forwarded ? 0 : 1;
        } else if (!lock.tryLock())
            return 1;
    }
    Panel panel(demo, guests, args.isSet("desktop-demo"));
    if (!demo && bus.isConnected() &&
        !bus.registerObject(path, &panel, QDBusConnection::ExportScriptableSlots))
        return 1;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
    engine.loadFromModule("Multitap.Panel", "Main");
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    if (!window) return 1;
    panel.window = window;
    if (!capture.isEmpty()) {
        QTimer::singleShot(12000, &app, [&] { app.exit(1); });
        auto save = [&] {
            if (!panel.session().value("connected").toBool()) return;
            QTimer::singleShot(250, &app, [&] { app.exit(window->grabWindow().save(capture) ? 0 : 1); });
        };
        QObject::connect(&panel, &Panel::changed, &app, save);
        save();
    }
    return app.exec();
}
