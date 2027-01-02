#include "resident.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>

static const auto itemPath = QStringLiteral("/StatusNotifierItem");
static const auto itemInterface = QStringLiteral("org.kde.StatusNotifierItem");

class Watcher final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(bool IsStatusNotifierHostRegistered MEMBER hosted)
public:
    bool hosted = false;
    int registrations = 0;
    int changes = 0;
    QString item;
public slots:
    void RegisterStatusNotifierItem(const QString &name)
    {
        item = name;
        ++registrations;
    }
    void toolTipChanged() { ++changes; }
signals:
    void StatusNotifierHostRegistered();
    void StatusNotifierHostUnregistered();
};

class ResidentTest final : public QObject
{
    Q_OBJECT
    // A different connection forces a real D-Bus round trip. A call on
    // the exporting connection could just return a native Qt value.
    QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "test-panel");

    static void checkTip(const QDBusConnection &bus, const QString &item, const QString &title,
                         const QString &subtitle)
    {
        auto get = QDBusMessage::createMethodCall(item, itemPath, "org.freedesktop.DBus.Properties", "Get");
        get << itemInterface << QStringLiteral("ToolTip");
        const QDBusPendingReply<QDBusVariant> reply = bus.asyncCall(get, 2000);
        QTRY_VERIFY(reply.isFinished());
        QVERIFY2(!reply.isError(), qPrintable(reply.error().message()));
        const auto value = reply.value().variant();
        QVERIFY(value.metaType() == QMetaType::fromType<QDBusArgument>());
        const auto data = value.value<QDBusArgument>();
        QCOMPARE(data.currentSignature(), "(sa(iiay)ss)");
        QString icon, heading, details;
        data.beginStructure();
        data >> icon;
        data.beginArray();
        QVERIFY(data.atEnd());
        data.endArray();
        data >> heading >> details;
        QVERIFY(data.atEnd());
        data.endStructure();
        QCOMPARE(icon, "test-icon");
        QVERIFY(!heading.isEmpty());
        QCOMPARE(heading, title);
        QCOMPARE(details, subtitle);
    }

    void invoke(const QDBusMessage &request)
    {
        const QDBusPendingReply<> reply = client.asyncCall(request, 2000);
        QTRY_VERIFY(reply.isFinished());
        QVERIFY2(!reply.isError(), qPrintable(reply.error().message()));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(client.isConnected());
        QVERIFY(client.baseService() != QDBusConnection::sessionBus().baseService());
    }
    void cleanupTestCase() { QDBusConnection::disconnectFromBus(client.name()); }

    void watcherLifetime()
    {
        Watcher watcher;
        const QString name = "org.kde.StatusNotifierWatcher";
        const QString path = "/StatusNotifierWatcher";
        QVERIFY(client.registerObject(path, &watcher, QDBusConnection::ExportAllContents));
        reliquary::Resident service("Example", "test-icon");
        QSignalSpy shown(&service, &reliquary::Resident::requested);
        QVERIFY(service.registered());
        QVERIFY(!service.available());
        QVERIFY(client.registerService(name));
        QTRY_COMPARE(watcher.registrations, 1);
        QVERIFY(!service.available());
        watcher.hosted = true;
        emit watcher.StatusNotifierHostRegistered();
        QTRY_VERIFY(service.available());
        QVERIFY(client.connect(watcher.item, itemPath, itemInterface, "NewToolTip", &watcher, SLOT(toolTipChanged())));
        checkTip(client, watcher.item, "Example", {});
        const QString summary = "Receiver &amp; headphones · 89%<br/>Keyboard · Charging";
        service.setToolTip(summary);
        service.setToolTip(summary);
        checkTip(client, watcher.item, "Example", summary);
        QTRY_COMPARE(watcher.changes, 1);
        watcher.hosted = false;
        emit watcher.StatusNotifierHostUnregistered();
        QTRY_VERIFY(!service.available());
        watcher.hosted = true;
        emit watcher.StatusNotifierHostRegistered();
        QTRY_VERIFY(service.available());
        QVERIFY(client.unregisterService(name));
        QTRY_VERIFY(!service.available());
        client.unregisterObject(path);
        service.setToolTip("Disconnected");

        // A replacement shell must see the latest value on its first
        // read, even if the resident hasn't emitted a signal to that shell.
        auto restarted = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "test-new-panel");
        const auto close = qScopeGuard([&] { QDBusConnection::disconnectFromBus(restarted.name()); });
        Watcher replacement;
        replacement.hosted = true;
        QVERIFY(restarted.registerObject(path, &replacement, QDBusConnection::ExportAllContents));
        QVERIFY(restarted.registerService(name));
        QTRY_VERIFY(service.available());
        QCOMPARE(replacement.registrations, 1);
        QCOMPARE(replacement.item, watcher.item);
        QVERIFY(restarted.connect(replacement.item, itemPath, itemInterface, "NewToolTip",
                                  &replacement, SLOT(toolTipChanged())));
        checkTip(restarted, replacement.item, "Example", "Disconnected");
        service.setToolTip("Disconnected");
        service.setToolTip({});
        checkTip(restarted, replacement.item, "Example", {});
        QTRY_COMPARE(replacement.changes, 1);
        QCOMPARE(shown.count(), 0);
        QVERIFY(restarted.unregisterService(name));
        restarted.unregisterObject(path);
    }
    void trayLifetime()
    {
        reliquary::Resident service("  ", "test-icon", true, "Profiles…");
        QVERIFY(service.registered());
        QSignalSpy shown(&service, &reliquary::Resident::requested);
        QSignalSpy secondary(&service, &reliquary::Resident::secondary);
        QSignalSpy shortcut(&service, &reliquary::Resident::shortcutRequested);
        QSignalSpy quit(&service, &reliquary::Resident::quitRequested);
        const auto name =
            QStringLiteral("org.kde.StatusNotifierItem-%1-1").arg(QCoreApplication::applicationPid());
        checkTip(client, name, QCoreApplication::applicationName(), {});
        auto token = QDBusMessage::createMethodCall(name, itemPath, itemInterface, "ProvideXdgActivationToken");
        token << QStringLiteral("grant");
        invoke(token);
        auto activate = QDBusMessage::createMethodCall(name, itemPath, itemInterface, "Activate");
        activate << 0 << 0;
        invoke(activate);
        QCOMPARE(shown.count(), 1);
        QCOMPARE(shown.at(0).at(0).toString(), "grant");
        QVERIFY(!shown.at(0).at(1).toBool());
        auto middle = QDBusMessage::createMethodCall(name, itemPath, itemInterface, "SecondaryActivate");
        middle << 0 << 0;
        invoke(middle);
        QCOMPARE(secondary.count(), 1);
        for (int id : {3, 1, 4, 2}) {
            auto event = QDBusMessage::createMethodCall(name, "/TrayMenu", "com.canonical.dbusmenu", "Event");
            event << id << QString("clicked") << QVariant::fromValue(QDBusVariant(0)) << uint(0);
            invoke(event);
        }
        QCOMPARE(shown.count(), 3);
        QVERIFY(shown.at(1).at(0).toString().isEmpty());
        QVERIFY(shown.at(1).at(1).toBool());
        QVERIFY(!shown.at(2).at(1).toBool());
        QCOMPARE(shortcut.count(), 1);
        QCOMPARE(quit.count(), 1);
    }
};

QTEST_GUILESS_MAIN(ResidentTest)
#include "resident.moc"
