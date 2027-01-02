#include "browser.h"
#include <QCommandLineParser>
#ifdef RELIQUARY_DBUS
#include <QCryptographicHash>
#include <QDBusConnection>
#else
#include <QFileOpenEvent>
#endif
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <optional>
#include <stop_token>
#include <functional>

#ifdef RELIQUARY_DBUS
import reliquary.activation;
#endif
import reliquary.application;
import reliquary.jobs;
import reliquary.settings;

class Instance : public QObject {
    Q_OBJECT
#ifdef RELIQUARY_DBUS
    Q_CLASSINFO("D-Bus Interface","org.refspec.Window")
#endif
public:
    Browser browser;
    QQuickWindow *window = nullptr;

#ifdef RELIQUARY_DBUS
public slots:
    Q_SCRIPTABLE void Activate(const QString &token,const QString &directory)
    {
        reliquary::activateWindow(window,token);
        if (QDir::isAbsolutePath(directory)) browser.open(directory);
    }
#else
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type()!=QEvent::FileOpen) return false;
        const auto path=static_cast<QFileOpenEvent *>(event)->file();
        if (path.isEmpty()) return false;
        browser.open(path);
        if (window) {
            window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
            window->raise();
            window->requestActivate();
        }
        return true;
    }
#endif
};

int main(int argc,char **argv)
{
    auto app = reliquary::desktopApplication(argc, argv);
    app.setOrganizationName("refspec");
#ifdef Q_OS_MACOS
    app.setOrganizationDomain("reliquary.org");
#endif
    app.setApplicationName("refspec");
    app.setApplicationDisplayName("Refspec");
    app.setDesktopFileName("refspec");
    app.setWindowIcon(QIcon(":/refspec.svg"));
    Browser::configureUi();
    QCommandLineParser parser;
    parser.addVersionOption();
    parser.addHelpOption();
    parser.addPositionalArgument("path","Repository or file in a worktree.","[path]");
    parser.addOption({"capture","Save a window capture and exit.","image"});
    parser.process(app);
    if (parser.positionalArguments().size()>1) parser.showHelp(1);
    const auto path = parser.positionalArguments().isEmpty() ? QString{}
        : QDir(parser.positionalArguments().first()).absolutePath();
    const bool capture = parser.isSet("capture");

    // Isolate the capture's settings projection. Native preferences on
    // macOS are shared even when a fixture sets HOME.
    std::optional<QTemporaryDir> captureSettings;
    if (capture) {
        if (!captureSettings.emplace().isValid()) return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,captureSettings->path());
    }
    reliquary::jobs::DrainOnExit drain;
    reliquary::startSettings();
    Instance instance;
    std::function<int()> claim;
#ifdef RELIQUARY_DBUS
    auto bus = QDBusConnection::sessionBus();
    if (!capture && bus.isConnected()) {
        auto display = qgetenv("WAYLAND_DISPLAY");
        if (display.isEmpty()) display = qgetenv("DISPLAY");
        const auto name = "org.refspec.Workspace.s" + QCryptographicHash::hash(display,QCryptographicHash::Sha256).toHex();
        const reliquary::Activation target{QString::fromLatin1(name),"/org/refspec/Window","org.refspec.Window",
                                            qEnvironmentVariable("XDG_ACTIVATION_TOKEN"),path};
        if (!bus.registerObject(target.path,&instance,QDBusConnection::ExportScriptableSlots)) return 1;
        claim=[target] {
            const auto result=target.claim(4000);
            return result==reliquary::Start::Primary ? -1 : int(result!=reliquary::Start::Forwarded);
        };
    }
#else
    if (!capture) app.installEventFilter(&instance);
#endif
    QQmlApplicationEngine engine;
    QTimer settled;
    return reliquary::jobs::launch([claim](std::stop_token) {
        return claim ? claim() : -1;
    },[&](int exitCode) {
        if (exitCode>=0) return app.exit(exitCode);
        auto &browser = instance.browser;
        // Explicit opens can discover Git and check ownership while the shell
        // and session snapshot load. Merge saved tabs around the current choice.
        browser.remember(!capture,path.isEmpty());
        if (!path.isEmpty()) {
            browser.open(path);
            reliquary::jobs::dispatch();
        }
        if (reliquary::adoptReadySettings()) reliquary::jobs::dispatch();
        engine.setInitialProperties({{"browser",QVariant::fromValue(&browser)},{"rememberWindow",!capture}});
        engine.loadFromModule("Refspec.App","Main");
        instance.window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        if (!instance.window) return app.exit(1);
        if (!capture) reliquary::watchClose(instance.window);

        if (capture) {
            settled.setSingleShot(true);
            settled.setInterval(350);
            QObject::connect(&settled,&QTimer::timeout,&app,[&] {
                if (browser.busy()) return;
                if (!browser.error().isEmpty()) qWarning().noquote() << browser.error();
                app.exit(instance.window->grabWindow().save(parser.value("capture")) && browser.error().isEmpty() ? 0 : 1);
            });
            QObject::connect(&browser,&Browser::activityChanged,&settled,[&] { settled.start(); });
            settled.start();
        }
    });
}

#include "main.moc"
