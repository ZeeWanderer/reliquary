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
#include <QTemporaryDir>
#include <memory>
#include <optional>
#include <stop_token>
#include <stdexcept>

import reliquary.jobs;
import reliquary.settings;
import reliquary.application;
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
        store.folders();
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
    bool headless = false, demo = false;
    for (int i = 1; i < argc; ++i) {
        const QByteArrayView arg(argv[i]);
        if (arg == "--") break;
        if (arg == "--root" || arg == "--capture") ++i;
        else if (arg == "--demo") demo = true;
        else if (arg == "--mcp") return reliquary::mcp::forward(argv, i, TRACKER_MCP);
        else if (arg == "--check" || arg == "-h" || arg == "--help" || arg == "--help-all")
            headless = true;
    }
    if (headless) return checkCatalogue(argc, argv);

    std::unique_ptr<QTemporaryDir> demoSettings;
    if (demo) {
        demoSettings=std::make_unique<QTemporaryDir>();
        if (!demoSettings->isValid()) return 1;
        qputenv("XDG_CONFIG_HOME",demoSettings->path().toUtf8());
        qputenv("XDG_STATE_HOME",demoSettings->path().toUtf8());
    }
    auto app = reliquary::desktopApplication(argc, argv);
    app.setOrganizationName("tracker");
    app.setApplicationName("tracker");
    try {
        CommandLine parser(app);
        DesktopInstance instance;
        std::function<DesktopInstance::Start()> claim;
        if (!parser.isSet("capture")) {
            const auto requested = parser.isSet("root") && !parser.isSet("demo")
                ? QDir(parser.value("root")).absolutePath() : QString{};
            claim=instance.prepare(requested,parser.isSet("demo"));
            if (!claim) return 1;
        }
        reliquary::jobs::DrainOnExit drain;
        reliquary::startSettings();
        const bool interactive = !parser.isSet("capture") && !parser.isSet("demo");
        const auto root = interactive ? parser.value("root") : parser.catalogue();
        QGuiApplication::setApplicationDisplayName("Tracker");
        QGuiApplication::setDesktopFileName("tracker");
        QGuiApplication::setWindowIcon(QIcon(":/tracker.svg"));
        QQuickStyle::setStyle("Basic");
        std::optional<Drawer> model;
        Account account;
        QQmlApplicationEngine engine;
        using Start=DesktopInstance::Start;
        return reliquary::jobs::launch([claim](std::stop_token) {
            return claim ? claim() : Start::Primary;
        },[&](Start result) {
            if (result!=Start::Primary) return app.exit(result==Start::Forwarded ? 0 : 1);
            auto &drawer=model.emplace(root,parser.isSet("capture") ? Drawer::Mode::Fixture : Drawer::Mode::Desktop);
            // Start reading the catalogue during engine construction when the
            // settings worker already knows its path. Never wait at this point.
            if (interactive) {
                reliquary::adoptReadySettings();
                drawer.watch();
            }
            engine.setInitialProperties({{"drawer",QVariant::fromValue(&drawer)},{"account",QVariant::fromValue(&account)},
                                         {"demo",parser.isSet("demo")},{"rememberWindow",interactive}});
            reliquary::adoptReadySettings();
            engine.loadFromModule("Tracker.App","Main");
            auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
            if (!window) return app.exit(1);
            if (!interactive) drawer.reload();
            instance.attach(window);
            if (interactive) reliquary::watchClose(window);
            if (parser.isSet("capture")) QTimer::singleShot(650,window,[&,window] {
                app.exit(window->grabWindow().save(parser.value("capture")) ? 0 : 1);
            });
        });
    } catch (const std::exception &e) {
        qCritical("%s",e.what());
        return 1;
    }
}
