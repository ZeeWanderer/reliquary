// Only the private virtual KWin fixture can supply a keyboard connection.
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLibrary>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QTest>
#include <memory>
#include <utility>

import crosspoint.assignments;
import crosspoint.dispatch;
import crosspoint.textoutput;

using namespace crosspoint::actions;
using Stream = std::pair<uint, QVariantMap>;
static const QString desktop = "org.freedesktop.portal.Desktop";
static const QString root = "/org/freedesktop/portal/desktop";

class KeyboardPortal final : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.RemoteDesktop")
    Q_PROPERTY(uint version MEMBER version)
public:
    QDBusConnection bus = QDBusConnection::sessionBus();
    QString compositor, session;
    uint version = 2, devices = 1;
    QVariantMap extra;
    bool valid = true, cancel = false, pending = false, missingEis = false;
    int opened = 0;
    QDBusMessage response;

    QDBusMessage revoke() const
    {
        auto msg = QDBusMessage::createSignal(session, "org.freedesktop.portal.Session", "Closed");
        msg << QVariantMap{};
        return msg;
    }

public slots:
    QDBusObjectPath CreateSession(const QVariantMap &options)
    {
        session = path("session", options.value("session_handle_token").toString());
        return request(options, {{"session_handle", session}});
    }
    QDBusObjectPath SelectDevices(const QDBusObjectPath &handle, const QVariantMap &options)
    {
        valid &= handle.path() == session && options.value("types").toUInt() == 1u &&
                 options.value("persist_mode").toUInt() == 0u && !options.contains("restore_token");
        return request(options, {});
    }
    QDBusObjectPath Start(const QDBusObjectPath &handle, const QString &parent, const QVariantMap &options)
    {
        valid &= handle.path() == session && parent.isEmpty();
        auto result = extra;
        result.insert("devices", devices);
        return request(options, result, true);
    }
    QDBusUnixFileDescriptor ConnectToEIS(const QDBusObjectPath &handle, const QVariantMap &options)
    {
        ++opened;
        if (!valid || handle.path() != session || !options.isEmpty() || compositor.isEmpty()) {
            valid = false;
            sendErrorReply(QDBusError::AccessDenied, "Fixture mismatch");
            return {};
        }
        auto call = QDBusMessage::createMethodCall(compositor, "/org/kde/KWin/EIS/RemoteDesktop",
                                                    "org.kde.KWin.EIS.RemoteDesktop", "connectToEIS");
        call << 1;
        const auto result = bus.call(call, QDBus::Block, 2000);
        if (result.type() != QDBusMessage::ReplyMessage || result.arguments().isEmpty()) {
            missingEis = result.errorName() == "org.freedesktop.DBus.Error.UnknownMethod" ||
                         result.errorName() == "org.freedesktop.DBus.Error.UnknownObject";
            sendErrorReply(QDBusError::NotSupported, "Virtual compositor lacks EIS");
            return {};
        }
        return result.arguments().first().value<QDBusUnixFileDescriptor>();
    }

private:
    QString path(const QString &kind, const QString &id)
    {
        valid &= !id.isEmpty();
        return root + "/" + kind + "/" + message().service().mid(1).replace('.', '_') + "/" + id;
    }
    QDBusObjectPath request(const QVariantMap &options, const QVariantMap &result, bool start = false)
    {
        const auto name = path("request", options.value("handle_token").toString());
        auto signal = QDBusMessage::createSignal(name, "org.freedesktop.portal.Request", "Response");
        signal << (start && cancel ? 1u : 0u) << result;
        if (start && pending)
            response = signal;
        else
            bus.send(signal); // Response can arrive before the method reply.
        return QDBusObjectPath(name);
    }
};

struct NoKeys final : Dispatcher::Sink {
    QString open(const QList<int> &, const QList<int> &) override { return {}; }
    bool send(int, bool) override { return false; }
    bool moveRelative(int, int) override { return false; }
    bool scroll(Wheel) override { return false; }
    void close() override {}
};

class TextTest final : public QObject
{
    Q_OBJECT
    KeyboardPortal portal;
private slots:
    void initTestCase()
    {
        QCOMPARE(qEnvironmentVariable("WAYLAND_DISPLAY"), "test");
        QCOMPARE(qEnvironmentVariable("XDG_RUNTIME_DIR"), QDir::homePath() + "/runtime");
        // The harness puts disposable homes under build/ regardless of
        // the caller's working directory. Verify its isolated session.
        QCOMPARE(QDir::tempPath(), QDir::homePath());
        QVERIFY(QDir::match("wayland-????????", QDir::home().dirName()));
        QVERIFY(QFile::exists(QDir::home().filePath("kwin.log")));
        auto *dbus = portal.bus.interface();
        QVERIFY(dbus);
        portal.compositor = dbus->serviceOwner("org.kde.KWin").value();
        QVERIFY(portal.compositor.startsWith(':'));
        const auto pid = dbus->servicePid(portal.compositor).value();
        QFile cmd("/proc/" + QString::number(pid) + "/cmdline");
        QVERIFY(cmd.open(QFile::ReadOnly));
        const auto args = cmd.readAll().split('\0');
        QVERIFY(args.contains("--virtual") && args.contains("--socket") && args.contains("test"));
        qDBusRegisterMetaType<Stream>();
        qDBusRegisterMetaType<QList<Stream>>();
        QVERIFY(portal.bus.registerObject(root, &portal, QDBusConnection::ExportAllContents));
        QVERIFY(portal.bus.registerService(desktop));
        QLibrary api("ei", 1);
        if (!api.resolve("ei_device_text_utf8"))
            QSKIP("Optional libei text capability unavailable");
    }

    void approval()
    {
        QString error;
        crosspoint::TextOutput output([&](const QString &result) { error = result; });
        QVERIFY(!output.send("x"));
        portal.version = 1;
        output.start();
        QTRY_VERIFY(error.contains("version 2"));
        portal.version = 2;
        portal.cancel = true;
        output.start();
        QTRY_VERIFY(error.contains("cancelled"));
        portal.cancel = false;
        portal.devices = 3;
        output.start();
        QTRY_VERIFY(error.contains("keyboard-only"));
        portal.devices = 1;
        error.clear();
        portal.extra = {{"clipboard_enabled", true}};
        output.start();
        QTRY_VERIFY(error.contains("keyboard-only"));
        error.clear();
        portal.extra = {{"streams", QVariant::fromValue(QList<Stream>{{1u, {}}})}};
        output.start();
        QTRY_VERIFY(error.contains("keyboard-only"));
        portal.extra.clear();
        portal.pending = true;
        output.start();
        QTRY_VERIFY(portal.response.type() == QDBusMessage::SignalMessage);
        output.stop();
        QVERIFY(portal.bus.send(portal.response));
        QTest::qWait(80);
        QVERIFY(!output.ready() && !output.send("x") && portal.valid);
        QCOMPARE(portal.opened, 0);
        portal.pending = false;
    }

    void enterAndRevoke()
    {
        portal.extra = {{"streams", QVariant::fromValue(QList<Stream>{})}, {"clipboard_enabled", false}};
        QQmlEngine engine;
        QQmlComponent window(&engine);
        window.setData(R"(
            import QtQuick
            Window {
                id: recipient
                visible: true
                width: 400
                height: 180
                property int returns: 0
                property alias value: target.text
                property alias focused: target.activeFocus
                TextEdit {
                    id: target
                    anchors.fill: parent
                    focus: true
                    textFormat: TextEdit.PlainText
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Return)
                            ++recipient.returns;
                        event.accepted = false;
                    }
                }
            }
        )", QUrl());
        QTRY_VERIFY(!window.isLoading());
        QVERIFY2(window.isReady(), qPrintable(window.errorString()));
        std::unique_ptr<QObject> target(window.create());
        QVERIFY(target);
        QTRY_VERIFY(target->property("focused").toBool());

        QString error;
        Dispatcher sink(std::make_unique<NoKeys>());
        QVERIFY(sink.start());
        crosspoint::TextOutput output([&](const QString &result) {
            error = result;
            if (!error.isEmpty())
                QVERIFY(sink.setTextOutput({}));
        });
        output.start();
        QTRY_VERIFY_WITH_TIMEOUT(output.ready() || !error.isEmpty(), 7000);
        QVERIFY(portal.valid);
        QCOMPARE(portal.opened, 1);
        if (error.contains("did not offer Unicode") || portal.missingEis)
            QSKIP("Virtual compositor lacks EIS text support");
        QVERIFY2(output.ready(), qPrintable(error));
        QVERIFY(!output.send("") && !output.send("ab") && !output.send("\r"));
        QString sent;
        QVERIFY(sink.setTextOutput([&](const QString &scalar) {
            if (!output.send(scalar))
                return false;
            sent += scalar;
            return true;
        }));
        const QString sample = QStringLiteral("AB æ Я界 🎵\t👩‍💻\nX");
        const Edge type{1, {}, Macro{Mode::Once, {{{}, 0, 0, Wheel::None, Actuation::Tap, sample}}}};
        QVERIFY(sink.apply("board", type, 0));
        for (int i = 0; i < sample.size() + 2 && sink.deadline() >= 0; ++i) {
            QTest::qWait(15);
            QVERIFY(sink.advance(sink.deadline()));
            if (sent.endsWith('\n')) {
                // Qt queues Return as a key but commits UTF-8 synchronously.
                // Check both sides of the boundary before advancing our fake
                // clock. A stalled receiver can otherwise apply X first.
                QCOMPARE(sent, sample.first(sample.indexOf('\n') + 1));
                QTRY_COMPARE(target->property("returns").toInt(), 1);
                QTRY_COMPARE(target->property("value").toString(), sent);
            }
        }
        QCOMPARE(sent, sample);
        QCOMPARE(target->property("returns").toInt(), 1);
        QTRY_COMPARE(target->property("value").toString(), sample);
        QVERIFY(!sink.playing("board"));
        QVERIFY(sink.apply("board", type, 1000));
        QTRY_COMPARE(target->property("value").toString(), sample + "A");
        QVERIFY(portal.bus.send(portal.revoke()));
        QTRY_VERIFY(!output.ready() && !sink.playing("board"));
        QVERIFY(!output.send("z"));
        QVERIFY(sink.advance(2000));
        QCOMPARE(target->property("value").toString(), sample + "A");
    }
};

QTEST_MAIN(TextTest)
#include "text.moc"
