#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QTest>
#include <QTemporaryDir>
#include <QTimer>

import reliquary.application;

// Run the portal outside the GUI process, as Qt negotiates the platform
// theme during startup. No request should reach the real desktop.
class Chooser final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.FileChooser")
    Q_PROPERTY(uint version READ version CONSTANT)
public:
    QTemporaryDir fixture;
    uint version() const { return 4; }
    QStringList requests;
public slots:
    QDBusObjectPath OpenFile(const QString &parent, const QString &, const QVariantMap &options)
    {
        const auto kind = options.value("directory").toBool() ? "folder" :
                          options.value("multiple").toBool() ? "multiple" : "single";
        return respond(parent, kind);
    }
    QDBusObjectPath SaveFile(const QString &parent, const QString &, const QVariantMap &)
    {
        return respond(parent, "save");
    }
private:
    QDBusObjectPath respond(const QString &parent, const QString &kind)
    {
        requests << (parent.startsWith("wayland:") ? kind : "unparented");
        const auto path = "/org/freedesktop/portal/desktop/request/test/r" + QString::number(requests.size());
        auto reply = QDBusMessage::createSignal(path,"org.freedesktop.portal.Request","Response");
        const auto url = [&](const QString &name) {
            return QUrl::fromLocalFile(fixture.filePath(name)).toString(QUrl::FullyEncoded);
        };
        QStringList urls;
        if (kind=="folder") urls << url("Sound test");
        if (kind=="multiple") urls << url("first.txt") << url("note#2.txt");
        reply << (kind=="save" ? 1u : 0u) << QVariantMap{{"uris",urls}};
        QTimer::singleShot(100,this,[bus=connection(),reply] { bus.send(reply); });
        return QDBusObjectPath(path);
    }
};

static int client(int &argc, char **argv)
{
    qunsetenv("QT_NO_XDG_DESKTOP_PORTAL");
    qputenv("QT_QUICK_BACKEND","software");
    auto app = reliquary::desktopApplication(argc, argv);
    if (app.platformName()!="wayland" || qEnvironmentVariableIsSet("QT_QPA_PLATFORMTHEME") ||
        qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) return 1;
    QQmlApplicationEngine engine;
    engine.loadData(R"(
        import QtQuick
        import QtQuick.Dialogs
        Window {
            visible: true
            FolderDialog {
                id: folder
                onAccepted: selectedFolder.toString().endsWith("Sound test") ? files.open() : Qt.exit(2)
            }
            FileDialog {
                id: files
                fileMode: FileDialog.OpenFiles
                onAccepted: selectedFiles.length===2 ? save.open() : Qt.exit(3)
            }
            FileDialog {
                id: save
                fileMode: FileDialog.SaveFile
                onAccepted: Qt.exit(4)
                onRejected: Qt.quit()
            }
            Component.onCompleted: Qt.callLater(folder.open)
        }
    )");
    if (engine.rootObjects().isEmpty()) return 5;
    QTimer::singleShot(6000,&app,[] { QCoreApplication::exit(6); });
    return app.exec();
}

int main(int argc, char **argv)
{
    if (argc>1) return client(argc,argv);
    QCoreApplication app(argc,argv);
    auto bus = QDBusConnection::sessionBus();
    Chooser chooser;
    if (!chooser.fixture.isValid() || !QDir(chooser.fixture.path()).mkdir("Sound test")) return 1;
    for (const auto *file : {"first.txt","note#2.txt"})
        if (!QFile(chooser.fixture.filePath(file)).open(QIODevice::WriteOnly)) return 1;
    if (!bus.registerService("org.freedesktop.portal.Desktop") ||
        !bus.registerObject("/org/freedesktop/portal/desktop",&chooser,QDBusConnection::ExportAllContents))
        return 1;
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start(app.applicationFilePath(),{"client"});
    if (!QTest::qWaitFor([&] { return process.state()==QProcess::NotRunning; },10000) ||
        process.exitStatus()!=QProcess::NormalExit || process.exitCode()!=0 ||
        chooser.requests!=QStringList{"folder","multiple","save"}) {
        qCritical() << "Picker requests" << chooser.requests << "child exit" << process.exitCode();
        return 1;
    }
    return 0;
}

#include "pickers.moc"
