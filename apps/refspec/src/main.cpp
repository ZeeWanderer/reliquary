#include "browser.h"
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTimer>

import reliquary.activation;

class Instance : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.refspec.Window")
public:
    Browser browser;
    QQuickWindow *window = nullptr;

public slots:
    Q_SCRIPTABLE void Activate(const QString &token,const QString &directory)
    {
        reliquary::activateWindow(window,token);
        if (QDir::isAbsolutePath(directory)) browser.open(directory);
    }
};

int main(int argc,char **argv)
{
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM") && qEnvironmentVariableIsSet("WAYLAND_DISPLAY"))
        qputenv("QT_QPA_PLATFORM","wayland");
    QGuiApplication app(argc,argv);
    app.setOrganizationName("refspec");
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

    Instance instance;
    auto bus = QDBusConnection::sessionBus();
    if (!capture && bus.isConnected()) {
        auto display = qgetenv("WAYLAND_DISPLAY");
        if (display.isEmpty()) display = qgetenv("DISPLAY");
        const auto name = "org.refspec.Workspace.s" + QCryptographicHash::hash(display,QCryptographicHash::Sha256).toHex();
        const reliquary::Activation target{QString::fromLatin1(name),"/org/refspec/Window","org.refspec.Window",
                                            qEnvironmentVariable("XDG_ACTIVATION_TOKEN"),path};
        if (!bus.registerObject(target.path,&instance,QDBusConnection::ExportScriptableSlots)) return 1;
        const auto result = target.claim(4000);
        if (result!=reliquary::Start::Primary) return result==reliquary::Start::Forwarded ? 0 : 1;
    }
    if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND") && app.platformName()=="wayland")
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);
    auto &browser = instance.browser;
    browser.remember(!capture,path.isEmpty());
    if (!path.isEmpty()) browser.open(path);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"browser",QVariant::fromValue(&browser)},{"rememberWindow",!capture}});
    engine.loadFromModule("Refspec.App","Main");
    instance.window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    if (!instance.window) return 1;

    QTimer settled;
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
    return app.exec();
}

#include "main.moc"
