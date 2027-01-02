// Private ScreenCast portal. The test runner starts only a synthetic red source.
#include "desk.h"
#include <QImage>
#include <QSignalSpy>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QTest>
#include <QThread>
#include <QTimer>
#include <QVariantMap>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <utility>

import crosspoint.screencast;

static const QString service = "org.freedesktop.portal.Desktop";
static const QString root = "/org/freedesktop/portal/desktop";
using Stream = std::pair<uint, QVariantMap>;

class Handles final : public QDBusVirtualObject
{
public:
    QStringList closed;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &bus) override
    {
        if (call.member() != "Close" || (call.interface() != "org.freedesktop.portal.Session" &&
                                         call.interface() != "org.freedesktop.portal.Request"))
            return false;
        closed.append(call.path());
        if (call.isReplyRequired())
            bus.send(call.createReply());
        return true;
    }
};

class Portal final : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.ScreenCast")
    Q_PROPERTY(uint version MEMBER version)
public:
    uint version = 6;
    uint node = qEnvironmentVariable("CROSSPOINT_TEST_NODE").toUInt();
    qulonglong serial = qEnvironmentVariable("CROSSPOINT_TEST_SERIAL").toULongLong();
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "fixture");
    Handles handles;
    QString session;
    QVariantMap selection;
    QDBusMessage pending;
    int opens = 0;
    bool early = false, hold = false, cancel = false, valid = true;

    bool install()
    {
        return bus.registerObject(root, this, QDBusConnection::ExportAllContents) &&
            bus.registerVirtualObject(root + "/request", &handles, QDBusConnection::SubPath) &&
            bus.registerVirtualObject(root + "/session", &handles, QDBusConnection::SubPath) &&
            bus.registerService(service);
    }
    ~Portal() override
    {
        bus.unregisterService(service);
        bus.unregisterObject(root, QDBusConnection::UnregisterTree);
        QDBusConnection::disconnectFromBus(bus.name());
    }
    QDBusMessage revoked() const
    {
        auto signal = QDBusMessage::createSignal(session, "org.freedesktop.portal.Session", "Closed");
        signal << QVariantMap{};
        return signal;
    }

public slots:
    QDBusObjectPath CreateSession(const QVariantMap &options)
    {
        session = path("session", options.value("session_handle_token").toString());
        return request(options, {{"session_handle", session}});
    }
    QDBusObjectPath SelectSources(const QDBusObjectPath &handle, const QVariantMap &options)
    {
        valid &= handle.path() == session;
        selection = options;
        return request(options, {});
    }
    QDBusObjectPath Start(const QDBusObjectPath &handle, const QString &parent, const QVariantMap &options)
    {
        valid &= handle.path() == session && parent.isEmpty();
        QVariantMap meta{{"source_type", 1u}};
        if (serial)
            meta["pipewire-serial"] = serial;
        const QList<Stream> streams{{node, meta}};
        return request(options, {{"streams", QVariant::fromValue(streams)}}, true);
    }
    QDBusUnixFileDescriptor OpenPipeWireRemote(const QDBusObjectPath &handle, const QVariantMap &)
    {
        ++opens;
        valid &= handle.path() == session;
        const auto socket = QFile::encodeName(QDir::homePath() + "/graph/pipewire-0");
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        QDBusUnixFileDescriptor fd;
        fd.giveFileDescriptor(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
        if (fd.isValid() && socket.size() < qsizetype(sizeof address.sun_path)) {
            std::memcpy(address.sun_path, socket.constData(), socket.size());
            if (::connect(fd.fileDescriptor(), reinterpret_cast<sockaddr *>(&address), sizeof address) == 0)
                return fd;
        }
        sendErrorReply(QDBusError::Failed, "Private graph unavailable");
        return {};
    }

private:
    QString path(const QString &kind, const QString &token)
    {
        valid &= !token.isEmpty();
        return root + "/" + kind + "/" + message().service().mid(1).replace('.', '_') + "/" + token;
    }
    QDBusObjectPath request(const QVariantMap &options, const QVariantMap &results, bool start = false)
    {
        const auto name = path("request", options.value("handle_token").toString());
        auto response = QDBusMessage::createSignal(name, "org.freedesktop.portal.Request", "Response");
        response << (start && cancel ? 1u : 0u) << results;
        const QDBusObjectPath result(name);
        if (start && hold) {
            pending = response;
        } else if (early) {
            setDelayedReply(true);
            bus.send(response);
            const auto reply = message().createReply(QVariant::fromValue(result));
            QTimer::singleShot(30, this, [this, reply] { bus.send(reply); });
        } else {
            QTimer::singleShot(0, this, [this, response] { bus.send(response); });
        }
        return result;
    }
};

struct Sample {
    int frames = 0, clears = 0;
    QString status;
    crosspoint::ScreenCast cast{
        [this](const QByteArray &frame) {
            QCOMPARE(QThread::currentThread(), QCoreApplication::instance()->thread());
            if (frame.isEmpty()) {
                ++clears;
                return;
            }
            static const auto red = QByteArray::fromHex("ff0000").repeated(64 * 36);
            QCOMPARE(frame.size(), red.size());
            QVERIFY(frame == red);
            ++frames;
        },
        [this](const QString &message) {
            QCOMPARE(QThread::currentThread(), QCoreApplication::instance()->thread());
            status = message;
        }};
};

class ScreenCastTest final : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        const auto home = QDir::homePath();
        QCOMPARE(home, QDir::currentPath());
        QCOMPARE(qEnvironmentVariable("CROSSPOINT_PRIVATE_SCREENCAST"), home);
        QCOMPARE(qEnvironmentVariable("XDG_RUNTIME_DIR"), home);
        QCOMPARE(qEnvironmentVariable("PIPEWIRE_RUNTIME_DIR"), home);
        QCOMPARE(qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS"), "unix:path=" + home + "/bus");
        QCOMPARE(qEnvironmentVariable("DBUS_SYSTEM_BUS_ADDRESS"), "unix:path=" + home + "/bus");
        QVERIFY(!qEnvironmentVariableIsSet("DISPLAY") && !qEnvironmentVariableIsSet("WAYLAND_DISPLAY"));
        QVERIFY(!QFile::exists(home + "/pipewire-0") && QFile::exists(home + "/graph/pipewire-0"));
        QVERIFY(qEnvironmentVariableIntValue("CROSSPOINT_TEST_NODE") > 0);
        QVERIFY(qEnvironmentVariable("CROSSPOINT_TEST_SERIAL").toULongLong() > 0);
        qDBusRegisterMetaType<Stream>();
        qDBusRegisterMetaType<QList<Stream>>();
    }

    void sampleAndRevoke()
    {
        Portal portal;
        QVERIFY(portal.install());
        Sample sample;
        QVERIFY(!sample.cast.active());
        sample.cast.start();
        QVERIFY(!sample.cast.sampling());
        QTRY_VERIFY_WITH_TIMEOUT(sample.frames >= 2 || !sample.cast.active(), 7500);
        QVERIFY2(sample.frames >= 2, qPrintable(sample.status));
        QVERIFY(sample.cast.active() && portal.valid);
        QVERIFY(sample.cast.sampling());
        QCOMPARE(portal.opens, 1);
        QCOMPARE(portal.selection.value("types").toUInt(), 1u);
        QCOMPARE(portal.selection.value("multiple", true).toBool(), false);
        QCOMPARE(portal.selection.value("cursor_mode").toUInt(), 1u);
        QCOMPARE(portal.selection.value("persist_mode", 1).toUInt(), 0u);
        QVERIFY(!portal.selection.contains("restore_token"));

        const int before = sample.frames;
        QVERIFY(QDBusConnection::sessionBus().send(portal.revoked()));
        QTRY_VERIFY(sample.frames > before);
        QVERIFY(sample.cast.active());
        const int clears = sample.clears;
        QVERIFY(portal.bus.send(portal.revoked()));
        QTRY_VERIFY(!sample.cast.active() && sample.clears > clears);
        QVERIFY(!sample.cast.sampling());
        QVERIFY(!sample.status.isEmpty());
        const int stopped = sample.frames;
        QTest::qWait(200);
        QCOMPARE(sample.frames, stopped);
    }

    void referenceAndRetry()
    {
        Portal portal;
        QVERIFY(portal.install());
        Desk desk(QDir::homePath() + "/settings", false, QDir::homePath() + "/fake");
        QSignalSpy ready(&desk, &Desk::pictureReady);
        QSignalSpy status(&desk, &Desk::pictureStatus);
        QSignalSpy outputs(&desk, &Desk::effectRequested);
        QCOMPARE(desk.requestStill(), -1);
        desk.setOutput({{"unlocked", true}});
        // A tray stream may already be using the same monitor. Neither
        // rejecting a snapshot nor completing one may revoke that stream.
        Sample live;
        live.cast.start();
        QTRY_VERIFY_WITH_TIMEOUT(live.frames > 0 || !live.cast.active(), 7500);
        QVERIFY2(live.frames > 0, qPrintable(live.status));
        const auto lightingSession = portal.session;
        portal.cancel = true;
        const int cancelled = desk.requestStill();
        QTRY_VERIFY(!status.isEmpty() && status.last()[2].toBool());
        QCOMPARE(status.last().first().toInt(), cancelled);
        QTRY_VERIFY(portal.handles.closed.contains(portal.session));
        QCOMPARE(portal.opens, 1);
        QVERIFY(!portal.handles.closed.contains(lightingSession));
        QVERIFY(ready.isEmpty());
        status.clear();
        portal.cancel = false;
        const int accepted = desk.requestStill();
        QVERIFY(accepted > cancelled);
        QTRY_VERIFY_WITH_TIMEOUT(!ready.isEmpty() || (!status.isEmpty() && status.last()[2].toBool()), 7500);
        QVERIFY2(!ready.isEmpty(), status.isEmpty() ? "No frame" : qPrintable(status.last()[1].toString()));
        QTRY_VERIFY(portal.handles.closed.contains(portal.session));
        QCOMPARE(portal.opens, 2);
        QVERIFY(portal.valid && !portal.handles.closed.contains(lightingSession));
        QCOMPARE(portal.selection.value("types").toUInt(), 1u);
        QCOMPARE(portal.selection.value("persist_mode", 1).toUInt(), 0u);
        QVERIFY(!portal.selection.contains("restore_token"));
        QCOMPARE(ready.first().first().toInt(), accepted);
        const auto picture = ready.first().last().toMap();
        QCOMPARE(picture.value("aspect").toDouble(), 4. / 3.);
        const auto url = picture.value("image").toByteArray();
        QCOMPARE(QImage::fromData(QByteArray::fromBase64(url.mid(url.indexOf(',') + 1))).size(), QSize(624, 468));
        const auto pixels = picture.value("pixels").toByteArray();
        QCOMPARE(pixels.size(), 64 * 36 * 3);
        QVERIFY(uchar(pixels[0]) > 230 && uchar(pixels[1]) < 20 && uchar(pixels[2]) < 20);
        const auto prior = live.frames;
        QTRY_VERIFY(live.frames >= prior + 2);
        QCOMPARE(ready.size(), 1);
        QVERIFY(outputs.isEmpty());
        live.cast.stop();
        QTRY_VERIFY(portal.handles.closed.contains(lightingSession));
    }

    void discardReference()
    {
        Portal portal;
        portal.hold = true;
        QVERIFY(portal.install());
        Desk desk(QDir::homePath() + "/settings", false, QDir::homePath() + "/fake");
        QSignalSpy ready(&desk, &Desk::pictureReady);
        QString prior;
        for (int reason = 0; reason < 4; ++reason) {
            desk.setOutput({{"unlocked", true}});
            const int ticket = desk.requestStill();
            QVERIFY(ticket > 0);
            QTRY_VERIFY(portal.pending.path() != prior);
            prior = portal.pending.path();
            if (reason == 0) desk.cancelPicture(ticket);
            if (reason == 1) desk.setOutput({{"unlocked", false}});
            if (reason == 2) {
                const int current = desk.requestPicture({}, 1);
                desk.cancelPicture(ticket);
                QTRY_COMPARE(ready.size(), 1);
                QCOMPARE(ready.takeFirst().first().toInt(), current);
            }
            if (reason == 3) desk.lostService();
            if (reason == 1 || reason == 3) QCOMPARE(desk.requestStill(), -1);
            QTRY_VERIFY(portal.handles.closed.contains(prior));
            QTRY_VERIFY(portal.handles.closed.contains(portal.session));
            QVERIFY(portal.bus.send(portal.pending));
        }
        QTest::qWait(100);
        QCOMPARE(portal.opens, 0);
        QVERIFY(ready.isEmpty());
    }

    void cancelAndRestart()
    {
        Portal portal;
        portal.version = 5;
        portal.serial = 0;
        portal.early = true;
        portal.cancel = true;
        QVERIFY(portal.install());
        Sample sample;
        sample.cast.start();
        QTRY_VERIFY(!portal.session.isEmpty() && portal.handles.closed.contains(portal.session));
        QVERIFY(!sample.cast.active() && !sample.frames && sample.clears && !sample.status.isEmpty());
        QCOMPARE(portal.opens, 0);
        portal.cancel = false;
        sample.cast.start();
        QTRY_VERIFY_WITH_TIMEOUT(sample.frames > 0 || !sample.cast.active(), 7500);
        QVERIFY2(sample.frames > 0, qPrintable(sample.status));
        QCOMPARE(portal.opens, 1);
        sample.cast.stop();
        QVERIFY(!sample.cast.active());
        QTRY_VERIFY(portal.handles.closed.contains(portal.session));
    }

    void discardStaleRequests()
    {
        Portal portal;
        portal.hold = true;
        QVERIFY(portal.install());
        Sample sample;
        sample.cast.start();
        QTRY_VERIFY(!portal.pending.path().isEmpty());
        const auto old = portal.pending;
        sample.cast.stop();
        QTRY_VERIFY(portal.handles.closed.contains(old.path()));
        QTRY_VERIFY(portal.handles.closed.contains(portal.session));
        sample.cast.start();
        QTRY_VERIFY(portal.pending.path() != old.path());
        QVERIFY(portal.bus.send(old));
        QVERIFY(QDBusConnection::sessionBus().send(portal.pending));
        QTest::qWait(150);
        QCOMPARE(portal.opens, 0);
        QVERIFY(portal.bus.send(portal.pending));
        QTRY_VERIFY_WITH_TIMEOUT(sample.frames > 0 || !sample.cast.active(), 7500);
        QVERIFY2(sample.frames > 0, qPrintable(sample.status));
        QCOMPARE(portal.opens, 1);
        const int clears = sample.clears;
        QVERIFY(portal.bus.unregisterService(service));
        QTRY_VERIFY(!sample.cast.active() && sample.clears > clears);
        QVERIFY(!sample.cast.sampling());
    }

    void missingSerial()
    {
        Portal portal;
        portal.serial = 0;
        QVERIFY(portal.install());
        Sample sample;
        sample.cast.start();
        QTRY_VERIFY(!portal.session.isEmpty() && portal.handles.closed.contains(portal.session));
        QVERIFY(!sample.cast.active() && sample.clears);
        QCOMPARE(portal.opens, 0);
        QCOMPARE(sample.frames, 0);
    }

    void staleTarget_data()
    {
        QTest::addColumn<uint>("version");
        QTest::newRow("removed node") << 5u;
        QTest::newRow("reused node ID") << 6u;
    }
    void staleTarget()
    {
        QFETCH(uint, version);
        Portal portal;
        portal.version = version;
        if (version == 5) {
            portal.serial = 0;
            portal.node = 2147483641;
        } else {
            // A perfectly good node ID still exists, but its serial no longer matches.
            portal.serial = 2147483641;
        }
        QVERIFY(portal.install());
        Sample sample;
        sample.cast.start();
        QTRY_COMPARE(portal.opens, 1);
        QTRY_VERIFY_WITH_TIMEOUT(!sample.cast.active() && sample.clears, 8000);
        QCOMPARE(sample.frames, 0);
        QTRY_VERIFY(portal.handles.closed.contains(portal.session));
    }
};

QTEST_GUILESS_MAIN(ScreenCastTest)
#include "screencast.moc"
