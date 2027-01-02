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
#include <optional>
#include <stop_token>
import multitap.control;
import reliquary.activation;
import reliquary.application;
import reliquary.jobs;
import reliquary.settings;

int main(int argc, char **argv)
{
    namespace control = multitap::control;
    if (control::isClient(argc, argv)) return control::run(argc, argv);
    auto app = reliquary::desktopApplication(argc, argv);
    Panel::configureUi();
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

    const QString path = control::path;
    auto bus = QDBusConnection::sessionBus();
    QLockFile lock(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/multitap.lock");
    reliquary::jobs::DrainOnExit drain;
    if (!demo) reliquary::startSettings();
    std::optional<Panel> model;
    QQmlApplicationEngine engine;
    QTimer snapshot;
    auto claim=[&lock,path,connected=bus.isConnected(),capture](std::stop_token) {
        if (!capture.isEmpty()) return reliquary::Start::Primary;
        if (!connected) return lock.tryLock() ? reliquary::Start::Primary : reliquary::Start::Failed;
        const reliquary::Activation activation{control::service,path,control::service,
                                               qEnvironmentVariable("XDG_ACTIVATION_TOKEN"),{}};
        return activation.claim(3000);
    };
    return reliquary::jobs::launch(std::move(claim),[&](reliquary::Start result) {
        if (result!=reliquary::Start::Primary) return app.exit(result==reliquary::Start::Forwarded ? 0 : 1);
        auto &panel=model.emplace(demo, guests, args.isSet("desktop-demo"));
        // Overlap the settings read and Steam presence probe with QML startup.
        reliquary::jobs::dispatch();
        if (capture.isEmpty() && bus.isConnected() &&
            !bus.registerObject(path, &panel, QDBusConnection::ExportScriptableSlots))
            return app.exit(1);
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        if (!demo) reliquary::adoptReadySettings();
        engine.loadFromModule("Multitap.Panel", "Main");
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        if (!window) return app.exit(1);
        panel.window = window;
        if (capture.isEmpty()) reliquary::watchClose(window);
        if (!capture.isEmpty()) {
            QTimer::singleShot(12000, &app, [&] { app.exit(1); });
            snapshot.setSingleShot(true);
            QObject::connect(&snapshot,&QTimer::timeout,&app,[&,window] {
                app.exit(window->grabWindow().save(capture) ? 0 : 1);
            });
            auto save = [&] {
                // Demo contacts arrive independently from the first session.
                // Wait only for capture. A live window can already show sockets.
                if (!panel.session().value("connected").toBool() ||
                    panel.filtering() || panel.friends().isEmpty()) {
                    snapshot.stop();
                    return;
                }
                if (!snapshot.isActive()) snapshot.start(250);
            };
            QObject::connect(&panel, &Panel::changed, &app, save);
            QObject::connect(&panel, &Panel::filteringChanged, &app, save);
            save();
        }
    });
}
