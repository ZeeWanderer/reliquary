#include "controller.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QTimer>
#include <QVariantMap>
#include <algorithm>
#include <stop_token>
#include <utility>
import crosspoint.devices;
import crosspoint.device_names;
import crosspoint.idle;
import crosspoint.power;
import crosspoint.tray;
import reliquary.jobs;

namespace jobs = reliquary::jobs;

using crosspoint::Idle;
using crosspoint::PowerPlan;

struct Controller::Standby
{
    struct Unit {
        PowerPlan plan;
        std::shared_ptr<Idle> timer;
        Idle::Phase phase = Idle::Phase::Active;
        QVariantMap battery;
        bool dismissed = false;
    };
    QMap<QString, Unit> units;
    QMap<QString, QVariantMap> supplies;
    QHash<QString, QString> sleeping;
    QHash<QString, QString> attachments;
    QStringList usbObservations;
    QMap<QString, int> identityAttempts;
    QTimer identityTimer;
    bool observedAttachments = false;
    Controller *host;
    QTimer settle;
    QJsonObject last;
    std::unique_ptr<crosspoint::TraySummary> tray;
    std::unique_ptr<QFileSystemWatcher> hotplug;
    QTimer fallback;
    bool watching = false, reporting = false, alerts = false, checking = false, checkReceivers = false;
    std::unique_ptr<QDBusServiceWatcher> provider;
    explicit Standby(Controller *controller) : host(controller)
    {
        fallback.setInterval(180000);
        fallback.setTimerType(Qt::VeryCoarseTimer);
        QObject::connect(&fallback, &QTimer::timeout, host, [this] { measure(); });
        settle.setSingleShot(true);
        settle.setInterval(180);
        QObject::connect(&settle, &QTimer::timeout, host, [this] { measure(); });
        identityTimer.setSingleShot(true);
        QObject::connect(&identityTimer, &QTimer::timeout, host, [this] { measure(); });
    }

    ~Standby() { observe(false); }

    // UPower tells us when to rescan. Read levels directly from the
    // matching HID parent so a laptop battery cannot become a peripheral.
    void observe(bool enable)
    {
        if (watching == enable)
            return;
        watching = enable;
        auto bus = QDBusConnection::systemBus();
        for (const QString signal : {"PropertiesChanged", "DeviceAdded", "DeviceRemoved"}) {
            const bool properties = signal == "PropertiesChanged";
            const QString interface = properties ? "org.freedesktop.DBus.Properties" : "org.freedesktop.UPower";
            const auto slot = properties ? SLOT(batteryProperties(QString,QVariantMap,QStringList)) : SLOT(batteryEvent());
            if (enable)
                bus.connect("org.freedesktop.UPower", {}, interface, signal, host, slot);
            else
                bus.disconnect("org.freedesktop.UPower", {}, interface, signal, host, slot);
        }
        if (enable) {
            provider = std::make_unique<QDBusServiceWatcher>(
                "org.freedesktop.UPower", bus, QDBusServiceWatcher::WatchForOwnerChange);
            QObject::connect(provider.get(), &QDBusServiceWatcher::serviceOwnerChanged, provider.get(),
                             [this](const QString &, const QString &, const QString &owner) {
                checking = false;
                reporting = !owner.isEmpty();
                host->batteryEvent();
            });
            auto request = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                           "org.freedesktop.DBus", "NameHasOwner");
            request << QStringLiteral("org.freedesktop.UPower");
            checking = true;
            auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(request, 1000), provider.get());
            QObject::connect(pending, &QDBusPendingCallWatcher::finished, provider.get(), [this](auto *call) {
                call->deleteLater();
                if (!checking)
                    return; // A provider change supersedes the initial query.
                checking = false;
                const QDBusPendingReply<bool> reply = *call;
                reporting = !reply.isError() && reply.value();
                measure();
            });
        } else {
            jobs::cancel(&settle, "crosspoint.supplies");
            usbObservations.clear();
            identityTimer.stop();
            identityAttempts.clear();
            checking = false;
            provider.reset();
            reporting = false;
            settle.stop();
        }
    }
    void measure()
    {
        if (host->suspending || (checking && !tray))
            return;
        identityTimer.stop();
        if (!reporting && !tray) {
            // No power provider is not an empty HID scan. Keep the last
            // attachment observations until an actual inventory arrives.
            supplies.clear();
            updateBatteries();
            return;
        }
        // The timer owns this read. Detaching the last observer destroys
        // it, so a late result cannot reach a replacement standby instance.
        if (!jobs::submit(&settle, "crosspoint.supplies", jobs::Lane::Io, jobs::Priority::Visible,
                          [this, root=host->deviceRoot, read=host->readPower](std::stop_token) {
            QVariantList batteries;
            auto devices = read ? read(root, &batteries) : crosspoint::powerDevices(root, &batteries);
            return [this, devices=std::move(devices), batteries=std::move(batteries)] { apply(devices, batteries); };
        }))
            settle.start();
    }

    void apply(QVariantList devices, const QVariantList &batteries)
    {
        identityTimer.stop();
        if (const auto delay = crosspoint::identityRetry(devices, identityAttempts))
            identityTimer.start(delay);
        crosspoint::labelDevices(devices, host->deviceNames);
        supplies.clear();
        if (tray && (!reporting || hotplug->directories().isEmpty()))
            fallback.start();
        else
            fallback.stop();
        // A radio child can stay enumerated through sleep. Retain an
        // observed disconnect on that attachment even without live access.
        QHash<QString, QString> asleep;
        QStringList woke;
        for (auto &item : devices) {
            auto device = item.toMap();
            const auto id = device.value("uid").toString();
            if (reporting && device.contains("charge"))
                supplies.insert(id, device);
            if (!crosspoint::hardware::traits(device).radio() || !device.value("identified").toBool())
                continue;
            const auto instance = device.value("instance").toString();
            if (instance.isEmpty())
                continue;
            if (device.value("presence") == "offline")
                asleep.insert(id, instance);
            else if (device.value("presence") == "online" && sleeping.value(id) == instance) {
                if (device.contains("charge") || device.value("powerOnline").toBool()) {
                    if (!device.value("verified").toBool() && crosspoint::hardware::traits(device).services.lighting && host->keyboards.contains(id))
                        woke.append(id);
                } else {
                    // An unreadable supply is not a wake. The receiver can
                    // stay enumerated throughout a long sleep.
                    asleep.insert(id, instance);
                    device["presence"] = "offline";
                    device["online"] = false;
                    item = device;
                }
            }
        }
        sleeping = std::move(asleep);
        // The kernel can leave a sleeping child in sysfs, including
        // through a cable handoff. A wake need not create a new /dev node.
        QHash<QString, QString> current;
        usbObservations.clear();
        for (const auto &entry : std::as_const(devices)) {
            const auto row = entry.toMap();
            if (row.value("verified").toBool() && row.value("online").toBool()) {
                // An identity can arrive before its region. The first
                // complete snapshot must still wake pending lamp and
                // Game Mode work, even if the HID child never changed.
                if (!crosspoint::keyboardLayoutPending(row))
                    current.insert(row.value("uid").toString(), row.value("instance").toString());
                if (row.contains("usbObservation"))
                    usbObservations.append(row.value("usbObservation").toString());
            }
        }
        const auto previous = std::exchange(attachments, current);
        // Initial grants have their own activation. The first inventory
        // establishes a baseline, otherwise Game Mode writes its mask twice.
        if (std::exchange(observedAttachments, true) && !host->suspending) {
            for (auto it = previous.cbegin(); it != previous.cend(); ++it)
                if (it.value() != current.value(it.key()))
                    emit host->attachmentChanged(it.key());
            for (auto it = current.cbegin(); it != current.cend(); ++it)
                if (!previous.contains(it.key()))
                    emit host->attachmentChanged(it.key());
        }
        if (tray)
            tray->update(devices, batteries, std::exchange(checkReceivers, false));
        updateBatteries();
        if (!host->suspending)
            for (const auto &id : woke)
                emit host->deviceResumed(id);
    }

    void updateBatteries()
    {
        if (!tray && alerts)
            host->observeCharge(supplies);
        for (auto it = units.begin(); it != units.end(); ++it) {
            it->battery = supplies.value(it.key());
            // Losing the reading hides the effect but does not start a
            // new low-battery episode on the same keyboard.
            if (it->dismissed && PowerPlan::batteryRecovered(it->battery))
                it->dismissed = false;
        }
        publish();
    }

    void suspend()
    {
        usbObservations.clear();
        identityTimer.stop();
        identityAttempts.clear();
        settle.stop();
        fallback.stop();
        jobs::cancel(&settle, "crosspoint.supplies");
        supplies.clear();
        for (auto &unit : units)
            unit.battery.clear();
        if (tray)
            tray->suspend();
        publish();
    }

    void publish()
    {
        QJsonObject state;
        for (auto it = units.cbegin(); it != units.cend(); ++it) {
            // Clearing a charge during suspend must not brighten a dimmed
            // keyboard. Reevaluate the applied stage on the fresh inventory.
            const auto stage = host->suspending ? last.value(it.key()).toObject().value("powerStage").toString()
                : it->plan.stage(it->phase == Idle::Phase::Inactive, it->phase == Idle::Phase::Dark,
                                 it->dismissed ? QVariantMap{} : it->battery);
            QJsonObject result{{"powerStage", stage}, {"plan", it->plan.fields()}};
            if (it->phase == Idle::Phase::Unavailable)
                result["idleUnavailable"] = true;
            if (it->plan.low != "none")
                result["battery"] = it->battery.value("battery").toString();
            state[it.key()] = result;
        }
        if (last != state) {
            last = state;
            emit host->powerChanged(state);
        }
    }
    void update(const QMap<QString, PowerPlan> &plans)
    {
        // Unrelated index saves should neither rescan the receiver nor
        // restart a timer. Explicit reload can retry a lost compositor.
        if (alerts == host->batteryAlerts() && units.size() == plans.size() &&
            std::ranges::all_of(units.keys(), [&](const auto &id) {
                const auto it = units.constFind(id);
                return it->phase != Idle::Phase::Unavailable && plans.contains(id) && plans.value(id) == it->plan;
            }))
            return;
        for (const auto &id : units.keys())
            if (!plans.contains(id))
                units.remove(id);
        alerts = host->batteryAlerts();
        bool battery = alerts || tray;
        for (auto it = plans.cbegin(); it != plans.cend(); ++it) {
            const auto id = it.key();
            auto &unit = units[id];
            const auto &plan = it.value();
            battery |= plan.low != "none";
            if (unit.plan.low != plan.low)
                unit.dismissed = false;
            if (unit.plan.idle != plan.idle || unit.plan.dark != plan.dark || unit.phase == Idle::Phase::Unavailable) {
                unit.timer.reset();
                unit.phase = Idle::Phase::Active;
                if (plan.idle || plan.dark)
                    unit.timer = std::make_shared<Idle>(plan.idle * 60000, plan.dark * 60000, [this, id](auto phase) {
                        units[id].phase = phase;
                        publish();
                    });
            }
            unit.plan = plan;
        }
        observe(battery);
        measure();
    }
};

void Controller::updateSuspendWatch()
{
    // The screen watch can outlive the editor and tray host (for example,
    // during voice capture). Keep the matching wake even if suspend itself
    // stops the last protected session.
    const bool needed = suspending || screen || !keyboards.isEmpty() || !liveMice.isEmpty() ||
                        !gameMode.isEmpty() || !assignments.isEmpty() || (standby && standby->watching);
    if (needed == suspendWatch)
        return;
    auto bus = QDBusConnection::systemBus();
    const QString service = "org.freedesktop.login1";
    const QString path = "/org/freedesktop/login1";
    const QString interface = "org.freedesktop.login1.Manager";
    if (needed)
        suspendWatch = bus.connect(service, path, interface, "PrepareForSleep", this, SLOT(prepareForSleep(bool)));
    else {
        bus.disconnect(service, path, interface, "PrepareForSleep", this, SLOT(prepareForSleep(bool)));
        suspendWatch = false;
    }
}

void Controller::prepareForSleep(bool active)
{
    if (!suspendWatch || active == suspending)
        return;
    suspending = active;
    ++screenGeneration;
    if (active) {
        suspendAlerts();
        emit screenAvailable(false);
        emit deviceReadingsExpired();
        if (standby)
            standby->suspend();
        return;
    }
    updateSuspendWatch();
    // A charging transition during suspend need not produce a UPower
    // signal. Coalesce one fresh inventory with any hotplug notifications.
    if (standby && standby->watching)
        batteryEvent();
    // USB and LIGHTSPEED can lose volatile lighting without changing a
    // single HID node or power report. Reuse the full redraw and bounded
    // retry. Typing remains paused until Plasma answers a fresh query.
    // A system wake is neither a manual Retry nor a replacement. Emit
    // one signal even if lighting and Game Mode share the same keyboard.
    auto devices = liveMice | gameMode;
    for (auto it = keyboards.cbegin(); it != keyboards.cend(); ++it)
        devices.insert(it.key());
    for (const auto &id : std::as_const(devices))
        emit deviceResumed(id);
    if (needsScreen())
        checkScreen();
}

void Controller::configurePower(const QJsonObject &prefs, const QMap<QString, bool> &choices)
{
    QMap<QString, PowerPlan> plans;
    for (auto it = choices.cbegin(); it != choices.cend(); ++it) {
        const auto plan = PowerPlan::read(prefs.value(it.key()));
        if (plan && plan->enabled())
            plans.insert(it.key(), *plan);
    }
    if (plans.isEmpty() && !batteryAlerts() && !(standby && standby->tray)) {
        if (standby) {
            const bool clearOutput = !standby->last.isEmpty();
            standby.reset();
            if (clearOutput)
                emit powerChanged({});
        }
        return;
    }
    if (!standby)
        standby = std::make_shared<Standby>(this);
    standby->update(plans);
}
void Controller::updateConnections(const QByteArray &next)
{
    if (observations != next) {
        observations = next;
        emit connectionsChanged();
    }
}
QString Controller::notificationTitle(const QString &id, const QString &fallback) const
{
    const auto model = standby && standby->tray ? standby->tray->model(id) : QString{};
    return crosspoint::deviceName(deviceNames, id, model.isEmpty() ? fallback : model);
}

void Controller::setDeviceMonitoring(bool available)
{
    if (available == bool(standby && standby->tray))
        return;
    if (available) {
        if (!standby)
            standby = std::make_shared<Standby>(this);
        standby->tray = std::make_unique<crosspoint::TraySummary>(
            [this](const QString &text) { emit traySummaryChanged(text); },
            [this](const QByteArray &data, const QMap<QString, QVariantMap> &headsets) {
                // An independent radio update must preserve pending mouse
                // and keyboard warnings, and vice versa.
                if (standby->alerts) {
                    auto readings = standby->supplies;
                    readings.insert(headsets);
                    observeCharge(readings);
                }
                updateConnections(data);
            });
        // hidraw hotplug includes receivers that have no kernel power supply.
        standby->hotplug = std::make_unique<QFileSystemWatcher>();
        standby->hotplug->addPath(deviceRoot == "/sys/bus/hid/devices" ? QStringLiteral("/dev") : deviceRoot);
        connect(standby->hotplug.get(), &QFileSystemWatcher::directoryChanged, this, &Controller::batteryEvent);
        standby->observe(true);
        standby->measure();
    } else {
        standby->hotplug.reset();
        standby->tray.reset();
        standby->fallback.stop();
        if (standby->alerts)
            observeCharge(standby->supplies);
        if (standby->units.isEmpty() && !standby->alerts)
            standby.reset();
        else
            standby->observe(standby->alerts || std::ranges::any_of(standby->units, [](const auto &unit) {
                return unit.plan.low != "none";
            }));
        updateConnections({});
        emit traySummaryChanged({});
    }
    updateSuspendWatch();
}

QStringList Controller::UsbAttachments() const
{
    // Answer from an existing survey. Never wake a device for list_devices.
    if (suspending || !standby || !standby->watching)
        return {};
    return standby->usbObservations;
}

void Controller::RefreshDevices()
{
    refreshInventory(true);
}

void Controller::RefreshAttachments()
{
    // The receiver directory only needs the Linux roster and power
    // supplies. Do not force unrelated cable or headset transactions.
    refreshInventory(false);
}

void Controller::refreshInventory(bool checkReceivers)
{
    if (calledFromDBus() && !editor.isEmpty() && message().service() == editor && standby && standby->tray) {
        standby->checkReceivers |= checkReceivers;
        standby->identityAttempts.clear();
        batteryEvent();
    }
}

void Controller::batteryEvent()
{
    if (!suspending && standby && standby->watching) {
        jobs::cancel(&standby->settle, "crosspoint.supplies");
        standby->settle.start();
    }
}
void Controller::batteryProperties(const QString &interface, const QVariantMap &changed, const QStringList &invalidated)
{
    if (interface != "org.freedesktop.UPower.Device")
        return;
    for (const auto field : {"Percentage", "State", "IsPresent", "Online", "BatteryLevel"})
        if (changed.contains(field) || invalidated.contains(field))
            return batteryEvent();
}
QVariantMap Controller::PowerStatus(const QString &id) const
{
    // Only report information already observed by this session. A timer
    // or a receiver reading is not evidence of delivery to the LEDs.
    QVariantMap info{{"monitoring", false}};
    if (!standby) return info;
    // The tray may know the charge without any lighting grant, including
    // a USB reading unavailable through the system power provider.
    if (!suspending) {
        const auto reading = standby->tray
            ? QJsonDocument::fromJson(observations).object().value(id).toObject().toVariantMap()
            : standby->supplies.value(id);
        if (reading.contains("charge"))
            for (const auto *field : {"charge", "battery", "discharging"})
                if (reading.contains(field)) info[field] = reading.value(field);
    }
    if (!standby->units.contains(id)) return info;
    const auto &unit = *standby->units.constFind(id);
    const auto stage = standby->last.value(id).toObject().value("powerStage").toString();
    const auto idle = !unit.timer ? "disabled" : unit.phase == Idle::Phase::Unavailable ? "unavailable"
                    : unit.timer->ready() ? "subscribed" : "starting";
    info["monitoring"] = true;
    info["stage"] = stage.isEmpty() ? QStringLiteral("normal") : stage;
    info["idleNotifications"] = QString::fromLatin1(idle);
    return info;
}
void Controller::stopLow(const QString &id)
{
    if (standby && standby->last.value(id).toObject().value("powerStage") == "low") {
        standby->units[id].dismissed = true;
        standby->publish();
    }
}
