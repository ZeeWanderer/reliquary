#include "resident.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QCoreApplication>
#include <utility>

struct TrayEntry {
    int id;
    QVariantMap properties;
    QVariantList children;
};
Q_DECLARE_METATYPE(TrayEntry)
QDBusArgument &operator<<(QDBusArgument &a, const TrayEntry &v)
{
    a.beginStructure();
    a << v.id << v.properties << v.children;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, TrayEntry &v)
{
    a.beginStructure();
    a >> v.id >> v.properties >> v.children;
    a.endStructure();
    return a;
}
namespace reliquary
{
class TrayMenu final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.canonical.dbusmenu")
    Q_PROPERTY(uint Version READ version CONSTANT)
public:
    explicit TrayMenu(Resident *service) : QObject(service), owner(service) {}
    uint version() const { return 4; }
    Resident *owner;
public slots:
    Q_SCRIPTABLE uint GetLayout(int parent, int depth, const QStringList &, TrayEntry &layout)
    {
        layout = {parent, {}, {}};
        auto option = [](int id, const QString &text) {
            return TrayEntry{id, {{"label", text}, {"enabled", true}, {"visible", true}}, {}};
        };
        QList<TrayEntry> items{option(1, "Show " + owner->title())};
        if (!owner->shortcut().isEmpty())
            items << option(4, owner->shortcut());
        if (owner->hasSettings())
            items << option(3, "Settings…");
        items << option(2, "Quit");
        for (const auto &item : items) {
            if (parent == item.id)
                layout = item;
            else if (!parent && depth)
                layout.children << QVariant::fromValue(item);
        }
        return 1;
    }
    Q_SCRIPTABLE bool AboutToShow(int) { return false; }
    Q_SCRIPTABLE void Event(int id, const QString &kind, const QDBusVariant &, uint)
    {
        if (kind != "clicked")
            return;
        if (id == 1)
            owner->show();
        if (id == 2)
            emit owner->quitRequested();
        if (id == 3 && owner->hasSettings())
            owner->show(true);
        if (id == 4)
            owner->openShortcut();
    }
};
static const auto watcher = QStringLiteral("org.kde.StatusNotifierWatcher");
static const auto path = QStringLiteral("/StatusNotifierWatcher");
Resident::Resident(QString name, QString icon, bool settings, QString shortcut)
    : withSettings(settings), appTitle(std::move(name)), iconPath(std::move(icon)), shortcutLabel(std::move(shortcut))
{
    if (appTitle.trimmed().isEmpty())
        appTitle = QCoreApplication::applicationName().trimmed();
    if (appTitle.isEmpty())
        appTitle = QStringLiteral("Reliquary");
    if (iconPath.isEmpty())
        return;
    qDBusRegisterMetaType<TrayEntry>();
    qDBusRegisterMetaType<TrayPixmap>();
    qDBusRegisterMetaType<TrayToolTip>();
    auto bus = QDBusConnection::sessionBus();
    service = "org.kde.StatusNotifierItem-" + QString::number(QCoreApplication::applicationPid()) + "-1";
    auto flags = QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAllProperties;
    if (!bus.registerService(service) ||
        !bus.registerObject("/StatusNotifierItem", this, flags | QDBusConnection::ExportScriptableSignals) ||
        !bus.registerObject(menu().path(), new TrayMenu(this), flags)) {
        bus.unregisterService(service);
        service.clear();
        return;
    }
    auto monitor = new QDBusServiceWatcher(watcher, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    // Losing the session bus ends ownership. A restarting tray watcher,
    // by contrast, only needs a fresh registration.
    bus.connect({}, "/org/freedesktop/DBus/Local", "org.freedesktop.DBus.Local", "Disconnected",
                this, SIGNAL(quitRequested()));
    connect(monitor, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                ++generation;
                accepted = false;
                setHosted(false);
                if (!owner.isEmpty())
                    announce();
            });
    for (const auto *signal : {"StatusNotifierHostRegistered", "StatusNotifierHostUnregistered"})
        bus.connect(watcher, path, watcher, signal, this, SLOT(checkHost()));
    announce();
}
void Resident::announce()
{
    auto request = QDBusMessage::createMethodCall(watcher, path, watcher, "RegisterStatusNotifierItem");
    request.setAutoStartService(false);
    request << service;
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, ticket = ++generation](auto *call) {
        call->deleteLater();
        if (ticket != generation || call->isError())
            return;
        accepted = true;
        checkHost();
    });
}
void Resident::checkHost()
{
    if (!accepted)
        return;
    auto query = QDBusMessage::createMethodCall(watcher, path, "org.freedesktop.DBus.Properties", "Get");
    query << watcher << QStringLiteral("IsStatusNotifierHostRegistered");
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(query), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, ticket = ++generation](auto *call) {
        call->deleteLater();
        if (ticket != generation)
            return;
        const QDBusPendingReply<QDBusVariant> reply = *call;
        setHosted(!reply.isError() && reply.value().variant().toBool());
    });
}
void Resident::setHosted(bool value)
{
    if (hosted == value)
        return;
    hosted = value;
    emit availabilityChanged(value);
}
Resident::~Resident()
{
    if (!registered())
        return;
    auto bus = QDBusConnection::sessionBus();
    bus.unregisterObject(menu().path());
    bus.unregisterObject("/StatusNotifierItem");
    bus.unregisterService(service);
}
QString Resident::id() const
{
    return QCoreApplication::applicationName();
}
QString Resident::title() const
{
    return appTitle;
}
TrayToolTip Resident::toolTip() const
{
    // Plasma owns the hover surface. This getter must only return cached data.
    return {iconPath, QList<TrayPixmap>{}, appTitle, tip};
}
void Resident::setToolTip(const QString &subtitle)
{
    if (tip == subtitle)
        return;
    tip = subtitle;
    emit NewToolTip();
}
void Resident::openShortcut()
{
    if (!shortcutLabel.isEmpty())
        emit shortcutRequested(std::exchange(activation, {}));
}
void Resident::show(bool settings)
{
    const auto token = std::exchange(activation, {});
    emit requested(token, settings);
}
} // namespace reliquary
#include "resident.moc"
