module;
#include "portal.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QTimer>
#include <QUuid>
#include <QVariantMap>
#include <functional>
#include <limits>
#include <memory>
#include <unistd.h>
#include <utility>

module crosspoint.portal;

namespace crosspoint
{
namespace
{
const QString desktop = "org.freedesktop.portal.Desktop";
const QString root = "/org/freedesktop/portal/desktop";
const QString cast = "org.freedesktop.portal.ScreenCast";
const QString remote = "org.freedesktop.portal.RemoteDesktop";
const QString sessionInterface = "org.freedesktop.portal.Session";
const QString requestInterface = "org.freedesktop.portal.Request";

QString token()
{
    return "crosspoint_" + QUuid::createUuid().toString(QUuid::Id128);
}

QString streamTarget(const QVariant &streams, uint version)
{
    if (streams.metaType() != QMetaType::fromType<QDBusArgument>())
        return {};
    const auto array = streams.value<QDBusArgument>();
    if (array.currentSignature() != "a(ua{sv})")
        return {};
    uint node = 0;
    QVariantMap properties;
    array.beginArray();
    if (!array.atEnd()) {
        array.beginStructure();
        array >> node >> properties;
        array.endStructure();
    }
    const bool single = array.atEnd();
    array.endArray();
    if (!single || !node || node == std::numeric_limits<uint>::max())
        return {};
    const auto source = properties.value("source_type");
    if ((version >= 3 || source.isValid()) && (source.typeId() != QMetaType::UInt || source.toUInt() != 1))
        return {};
    // A reused node ID can refer to an entirely different stream.
    const auto serial = properties.value("pipewire-serial");
    if (version < 6 && !serial.isValid())
        return "path=" + QString::number(node);
    if (serial.typeId() != QMetaType::ULongLong || !serial.toULongLong() ||
        serial.toULongLong() == std::numeric_limits<qulonglong>::max())
        return {};
    return "target-object=" + QString::number(serial.toULongLong());
}

bool keyboardOnly(const QVariantMap &result)
{
    const auto devices = result.value("devices");
    if (devices.typeId() != QMetaType::UInt || devices.toUInt() != 1)
        return false;
    const auto clipboard = result.value("clipboard_enabled");
    if (clipboard.isValid() && (clipboard.typeId() != QMetaType::Bool || clipboard.toBool()))
        return false;
    // An empty stream array also represents a grant without any screen.
    if (!result.contains("streams"))
        return true;
    const auto streams = result.value("streams");
    if (streams.metaType() != QMetaType::fromType<QDBusArgument>())
        return false;
    const auto array = streams.value<QDBusArgument>();
    if (array.currentSignature() != "a(ua{sv})")
        return false;
    array.beginArray();
    const bool empty = array.atEnd();
    array.endArray();
    return empty;
}
}

class Portal::Impl final : public QObject
{
public:
    class Session;
    Impl(Kind kind, Opened opened, Failure failure, std::function<void()> opening)
        : kind(kind), opened(std::move(opened)), failure(std::move(failure)), opening(std::move(opening)) {}
    void stop();
    Session *session = nullptr;
    const Kind kind;
    Opened opened;
    Failure failure;
    std::function<void()> opening;
};

class Portal::Impl::Session final : public PortalReceiver
{
public:
    explicit Session(Impl &owner)
        : PortalReceiver(&owner), owner(owner), keyboard(owner.kind == Kind::Keyboard)
    {
        deadline.setSingleShot(true);
        connect(&deadline, &QTimer::timeout, this, [this] {
            fail(keyboard ? "Keyboard portal timed out" : "Screen sharing portal timed out");
        });
        connect(&service, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &previous, const QString &) {
                if (!previous.isEmpty() && (portal.isEmpty() || previous == portal))
                    revoked();
            });
    }

    void begin()
    {
        if (!bus.isConnected() || !bus.connectionCapabilities().testFlag(QDBusConnection::UnixFileDescriptorPassing))
            return fail(keyboard ? "Keyboard access requires a desktop session bus with file descriptor support"
                                 : "Screen sharing requires a desktop session bus with file descriptor support");
        auto get = QDBusMessage::createMethodCall(desktop, root, "org.freedesktop.DBus.Properties", "Get");
        get << interfaceName() << QString("version");
        call(get, "v", [this](const QDBusMessage &reply) {
            const auto value = reply.arguments().first().value<QDBusVariant>().variant();
            if (value.typeId() != QMetaType::UInt || !value.toUInt())
                return unavailable();
            version = value.toUInt();
            if (keyboard && version < 2)
                return fail("Keyboard access requires Remote Desktop portal version 2");
            // Reading the version also activates the portal. Qt exposes the
            // sender on signals but leaves service() empty on method replies.
            // Pin subsequent calls and subscriptions to this unique owner.
            auto lookup = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                          "org.freedesktop.DBus", "GetNameOwner");
            lookup << desktop;
            call(lookup, "s", [this](const QDBusMessage &ownerReply) {
                portal = ownerReply.arguments().first().toString();
                if (!portal.startsWith(':'))
                    return unavailable();
                const auto id = token();
                handle = path("session", id);
                if (!bus.connect(portal, handle, sessionInterface, "Closed", this, SLOT(notified(QDBusMessage))))
                    return fail(keyboard ? "Cannot watch the keyboard session" : "Cannot watch the screen sharing session");
                request("CreateSession", {{"session_handle_token", id}});
            });
        });
    }

    void shutdown()
    {
        deadline.stop();
        if (!pending.isEmpty())
            bus.send(QDBusMessage::createMethodCall(portal, pending, requestInterface, "Close"));
        if (!handle.isEmpty())
            bus.send(QDBusMessage::createMethodCall(portal, handle, sessionInterface, "Close"));
        QDBusConnection::disconnectFromBus(bus.name());
    }

private:
    Impl &owner;
    const bool keyboard;
    // One bus identity per gesture. Closing it also revokes any grant that
    // races stop() while CreateSession is still in flight.
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, token());
    QDBusServiceWatcher service{desktop, bus, QDBusServiceWatcher::WatchForOwnerChange};
    QString portal, handle, pending, step;
    uint version = 0;
    QDBusMessage early;
    bool accepted = false;
    QTimer deadline;

    const QString &interfaceName() const { return keyboard ? remote : cast; }
    bool live() const { return owner.session == this; }

    void fail(const QString &reason)
    {
        if (!live())
            return;
        auto report = owner.failure;
        owner.stop();
        report(reason);
    }

    void unavailable()
    {
        fail(keyboard ? "Remote Desktop portal unavailable" : "Screen sharing portal unavailable");
    }

    void revoked()
    {
        fail(keyboard ? "Keyboard access stopped" : "Sharing stopped");
    }

    QString path(const QString &kind, const QString &id) const
    {
        return root + "/" + kind + "/" + bus.baseService().mid(1).replace('.', '_') + "/" + id;
    }

    void call(const QDBusMessage &method, const QString &signature,
              std::function<void(const QDBusMessage &)> next)
    {
        auto *watch = new QDBusPendingCallWatcher(bus.asyncCall(method, 8000), this);
        const bool openingEis = method.member() == "ConnectToEIS";
        connect(watch, &QDBusPendingCallWatcher::finished, this,
                [this, watch, signature, openingEis, next = std::move(next)] {
            watch->deleteLater();
            if (!live())
                return;
            const auto reply = watch->reply();
            if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != signature)
                return openingEis ? fail("Cannot open the keyboard connection") : unavailable();
            next(reply);
        });
    }

    void request(const QString &method, QVariantMap options)
    {
        const auto id = token();
        options["handle_token"] = id;
        step = method;
        pending = path("request", id);
        accepted = false;
        if (!bus.connect(portal, pending, requestInterface, "Response", this, SLOT(notified(QDBusMessage))))
            return fail(keyboard ? "Cannot watch the keyboard request" : "Cannot watch the screen sharing request");
        auto msg = QDBusMessage::createMethodCall(portal, root, interfaceName(), method);
        if (method != "CreateSession")
            msg << QVariant::fromValue(QDBusObjectPath(handle));
        if (method == "Start")
            msg << QString();
        else
            deadline.start(15000);
        msg << options;
        call(msg, "o", [this](const QDBusMessage &reply) {
            if (reply.arguments().first().value<QDBusObjectPath>().path() != pending)
                return fail(keyboard ? "Unexpected keyboard request" : "Unexpected screen sharing request");
            accepted = true;
            if (early.type() == QDBusMessage::SignalMessage)
                response(std::exchange(early, {}));
        });
    }

    void notified(const QDBusMessage &message) override
    {
        if (!live() || message.service() != portal)
            return;
        if (message.path() == handle && message.interface() == sessionInterface && message.member() == "Closed") {
            handle.clear();
            return revoked();
        }
        if (message.path() != pending || message.interface() != requestInterface ||
            message.member() != "Response")
            return;
        if (message.signature() != "ua{sv}")
            return unavailable();
        // The signal may precede the method reply. Only consume it after
        // verifying that the returned request path matches our subscription.
        if (accepted)
            response(message);
        else if (early.type() == QDBusMessage::InvalidMessage)
            early = message;
    }

    void response(const QDBusMessage &message)
    {
        deadline.stop();
        pending.clear();
        const auto args = message.arguments();
        const auto code = args.first().toUInt();
        if (code) {
            if (keyboard)
                return fail(code == 1 ? "Keyboard access cancelled" : "Keyboard access declined");
            return fail(code == 1 ? "Sharing cancelled" : "Screen sharing request declined");
        }
        const auto result = qdbus_cast<QVariantMap>(args.last());
        if (step == "CreateSession") {
            if (result.value("session_handle").toString() != handle)
                return fail(keyboard ? "Unexpected keyboard session" : "Unexpected screen sharing session");
            if (keyboard)
                return request("SelectDevices", {{"types", 1u}, {"persist_mode", 0u}});
            QVariantMap options{{"types", 1u}, {"multiple", false}};
            if (version >= 2)
                options["cursor_mode"] = 1u;
            if (version >= 4)
                options["persist_mode"] = 0u;
            return request("SelectSources", options);
        }
        if (step == "SelectSources" || step == "SelectDevices")
            return request("Start", {});

        QString target;
        if (keyboard) {
            if (!keyboardOnly(result))
                return fail("Portal did not grant keyboard-only access");
        } else {
            target = streamTarget(result.value("streams"), version);
            if (target.isEmpty())
                return fail("Cannot identify a single shared monitor");
        }
        auto open = QDBusMessage::createMethodCall(portal, root, interfaceName(),
                                                  keyboard ? "ConnectToEIS" : "OpenPipeWireRemote");
        open << QVariant::fromValue(QDBusObjectPath(handle)) << QVariantMap{};
        call(open, "h", [this, target](const QDBusMessage &reply) {
            const auto fd = reply.arguments().first().value<QDBusUnixFileDescriptor>();
            if (fd.fileDescriptor() <= STDERR_FILENO)
                return fail(keyboard ? "Cannot open the keyboard connection" : "Missing PipeWire screen sharing connection");
            auto opened = owner.opened;
            opened(fd, target);
        });
        if (auto opening = owner.opening)
            opening();
    }
};

void Portal::Impl::stop()
{
    if (auto *old = std::exchange(session, nullptr)) {
        old->shutdown();
        old->deleteLater();
    }
}

Portal::Portal(Kind kind, Opened opened, Failure failure, std::function<void()> opening)
    : impl(std::make_unique<Impl>(kind, std::move(opened), std::move(failure), std::move(opening))) {}
Portal::~Portal() { stop(); }
void Portal::stop() { impl->stop(); }
void Portal::start()
{
    if (impl->session)
        return;
    impl->session = new Impl::Session(*impl);
    impl->session->begin();
}
}
