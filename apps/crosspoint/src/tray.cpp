module;
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSocketNotifier>
#include <QTextBoundaryFinder>
#include <QTimer>
#include <QVariantList>
#include <stop_token>
#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

module crosspoint.tray;
import crosspoint.devices;
import crosspoint.headset;
import reliquary.jobs;

namespace crosspoint
{
namespace
{
// Only a verified cable attachment without a usable system supply needs
// a fallback. Keep the descriptor closed between reads. Replacing the
// attachment destroys this job owner, even if the profile stays the same.
struct Cable final : QObject {
    QString instance;
    QVariantMap reading;
    QTimer refresh;
    bool retryAvailable = true;

    Cable(const QString &hid, std::function<void()> notify) : instance(hid)
    {
        refresh.setSingleShot(true);
        connect(&refresh, &QTimer::timeout, this, [this, hid, notify] {
            namespace jobs = reliquary::jobs;
            const auto accept = [this, notify](const QVariantMap &result) {
                reading = result;
                // A cable can be visible before the first battery reply.
                // Retry once per gap, then return to the normal cadence.
                const int charge = result.value("charge", -1).toInt();
                const bool retry = charge < 0 && retryAvailable;
                retryAvailable = charge >= 0;
                refresh.start(retry ? 1800 : charge == 100 ? 180000 : 60000);
                notify();
            };
            if (!jobs::submit(this, "crosspoint.wiredCharge", jobs::Lane::Io, jobs::Priority::Idle,
                              [hid, accept](std::stop_token stop) {
                return [accept, result=wiredBattery(hid, stop)] { accept(result); };
            }, {.resource = "crosspoint.wiredCharge/" + hid}))
                accept({});
        });
        refresh.start(0);
    }
};

// One event subscription per attached receiver. A missed event can delay a
// reading until the next check, but a failed check never leaves a stale level.
struct Receiver final : QObject {
    QString path, instance;
    QVariantMap battery;
    bool offline = false;
    qint64 radioGeneration = 0;
    bool refreshPending = false;
    bool suspended = false;
    std::function<void()> changed;
    QTimer refresh;
    std::shared_ptr<HeadsetCharge> sample;
    std::unique_ptr<QSocketNotifier> events;
    int retrySeconds = 15;

    Receiver(const QString &unit, const QString &usbPath, const QString &hid, std::function<void()> notify)
        : path(usbPath), instance(hid), changed(std::move(notify))
    {
        refresh.setSingleShot(true);
        connect(&refresh, &QTimer::timeout, this, [this, unit] {
            // Keep watching the link while a worker takes the receiver lock.
            // The editor may be waiting to apply a change on the same USB node.
            // A cancelled probe may still hold the lock across suspend. Queue
            // its replacement behind it so wake does not hit the busy backoff.
            refreshPending = false;
            const auto generation = radioGeneration;
            namespace jobs = reliquary::jobs;
            if (!jobs::submit(this, "crosspoint.headsetCharge", jobs::Lane::Io, jobs::Priority::Idle,
                              [this, unit, usb=path, generation](std::stop_token) {
                return [this, generation, reading=checkHeadsetCharge(unit, usb)] { accept(reading, generation); };
            }, {.resource = "crosspoint.headsetCharge/" + path}))
                accept({}, generation);
        });
        refresh.start(0);
    }

    void requestRefresh(int delay)
    {
        if (suspended) {
            suspended = false;
            refresh.start(0);
        } else if (!refresh.isActive()) // One read is already in flight.
            refreshPending = true;
        else if (refresh.remainingTime() > delay)
            refresh.start(delay);
    }

    void suspend()
    {
        // The USB node can survive a complete radio session change. Drop
        // queued events as well as reads that started before system sleep.
        suspended = true;
        refresh.stop();
        refreshPending = false;
        reliquary::jobs::cancel(this, "crosspoint.headsetCharge");
        events.reset();
        sample.reset();
        battery.clear();
        ++radioGeneration;
    }

    void accept(const std::shared_ptr<HeadsetCharge> &reading, qint64 generation)
    {
        // A disconnect takes precedence over a poll started before it.
        if (generation != radioGeneration) {
            refresh.start(offline && !refreshPending && events && events->isEnabled() ? 600000 : 750);
            return;
        }
        if (reading) {
            retrySeconds = 15;
            battery = reading->battery;
            if (!offline && !reading->feature)
                ++radioGeneration;
            offline = !reading->feature;
            if (events && events->isEnabled() && sample->bridge == reading->bridge) {
                // Keep unread notifications on the existing descriptor.
                sample->feature = reading->feature;
            } else {
                events.reset();
                sample = reading;
                if (sample->descriptor >= 0) {
                    events = std::make_unique<QSocketNotifier>(sample->descriptor, QSocketNotifier::Read);
                    connect(events.get(), &QSocketNotifier::activated, this, [this] {
                        if (receiveEvents())
                            changed();
                    });
                }
            }
            refresh.start(events ? (sample->feature ? 180000 : 600000) : 60000);
        } else {
            battery.clear();
            refresh.start(retrySeconds * 1000);
            retrySeconds = std::min(300, 2 * retrySeconds);
        }
        if (refreshPending)
            refresh.start(750);
        // A disconnect may have arrived while the worker result waited
        // for the event loop, including before the first subscription.
        if (events && events->isEnabled())
            receiveEvents();
        changed();
    }

    bool receiveEvents()
    {
        using Event = HeadsetCharge::Event;
        switch (sample->readEvents()) {
        case Event::None:
            return false;
        case Event::Refresh:
            requestRefresh(750);
            return false;
        case Event::Offline:
            // The radio can sleep again before a wake poll delivers its
            // first result. Invalidate it even if the last snapshot was asleep.
            if (!offline || !refresh.isActive())
                ++radioGeneration;
            offline = true;
            battery.clear();
            if (refresh.isActive())
                refresh.start(600000);
            break;
        case Event::Lost:
            events->setEnabled(false);
            ++radioGeneration;
            // Losing the observer is not evidence that the radio woke up.
            battery.clear();
            if (refresh.isActive())
                refresh.start(1000);
            break;
        }
        return true;
    }
};

// The Plasma subtitle wraps and stops at eight lines. Preserve the end
// of the label as well as the start (often a unit suffix or model number).
QString compactName(const QString &name, qsizetype limit)
{
    if (name.size() <= limit) return name;
    QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, name);
    constexpr qsizetype suffix = 5;
    graphemes.setPosition(limit - suffix);
    const auto left = graphemes.toPreviousBoundary();
    graphemes.setPosition(name.size() - suffix - 1);
    const auto right = graphemes.toNextBoundary();
    return name.left(left) + "…" + name.mid(right);
}

QString trayRow(const QString &name, const QString &link, const QString &label, const QVariantMap &reading)
{
    const auto prefix = link.isEmpty() || label == link ? QString{} : link + " · ";
    auto value = label.toHtmlEscaped();
    if (reading.contains("charge")) {
        const auto percent = QString::number(reading.value("charge").toInt()) + "%";
        if (label.startsWith(percent))
            value = "<b>" + percent + "</b>" + value.mid(percent.size());
    }
    // A conservative text budget for the shell. Keep the tray independent
    // of font measurement and Qt Gui. Normal names fit unchanged.
    const auto limit = std::clamp<qsizetype>(36 - prefix.size() - label.size(), 10, 21);
    return compactName(name, limit).toHtmlEscaped() + " · " + prefix.toHtmlEscaped() + value;
}
} // namespace

struct TraySummary::State {
    std::function<void(const QString &)> publish;
    Observations connections;
    QVariantList devices, batteries;
    QMap<QString, std::shared_ptr<Cable>> cables;
    QMap<QString, std::shared_ptr<Receiver>> receivers;
    QString last;

    void render()
    {
        const auto count = devices.size() + batteries.size();
        constexpr int lines = 8;
        const int capacity = count > lines ? lines - 1 : lines;
        QStringList rows;
        QMap<QString, int> copies;
        for (int i = 0; i < capacity && i < devices.size(); ++i)
            ++copies[devices.at(i).toMap().value("name").toString().simplified()];
        QJsonObject observations;
        QMap<QString, QVariantMap> headsets;
        for (const auto &item : devices) {
            const auto device = item.toMap();
            const auto id = device.value("uid").toString();
            const auto receiver = receivers.value(id);
            const auto cable = cables.value(id);
            const auto &level = receiver ? receiver->battery : cable ? cable->reading : device;
            auto label = level.value("battery").toString();
            auto presence = device.value("presence").toString();
            if (!device.value("online").toBool()) {
                label = "Offline";
            } else if (receiver) {
                if (receiver->offline) {
                    presence = "receiverOnly";
                    label = "Receiver only";
                } else if (!label.isEmpty()) {
                    presence = "online";
                    auto reading = receiver->battery;
                    reading.insert("name", device.value("name"));
                    headsets.insert(id, reading);
                }
            }
            // Keep the editor snapshot independent of tooltip length,
            // aliases and markup. Bind every observation to its HID instance.
            QJsonObject state{{"instance", device.value("instance").toString()}, {"presence", presence}};
            if (receiver && receiver->radioGeneration)
                state.insert("radioGeneration", receiver->radioGeneration);
            if (presence == "online" && !label.isEmpty())
                state.insert("battery", label);
            if (presence == "online" && level.contains("charge")) {
                state.insert("charge", level.value("charge").toInt());
                if (receiver && level.contains("batteryStatus"))
                    state.insert("batteryStatus", level.value("batteryStatus").toInt());
                if (level.contains("discharging"))
                    state.insert("discharging", level.value("discharging").toBool());
            }
            observations.insert(id, state);
            if (rows.size() >= capacity)
                continue;
            const auto name = device.value("name").toString().simplified();
            const auto link = copies.value(name) > 1 ? device.value("link").toString() : QString{};
            if (label.isEmpty())
                label = hardware::traits(device).cable() ? "USB" : "Charge unavailable";
            rows << trayRow(name, link, label, level);
        }
        connections(QJsonDocument(observations).toJson(QJsonDocument::Compact), headsets);
        // These are display-only samples. They cannot enter the connection
        // registry, editor observations, alerts or live permission routing.
        for (const auto &item : std::as_const(batteries)) {
            if (rows.size() >= capacity)
                break;
            const auto sample = item.toMap();
            rows << trayRow(sample.value("name").toString().simplified(), {}, sample.value("battery").toString(), sample);
        }
        if (count > rows.size())
            rows << QString("+ %1 more").arg(count - rows.size());
        const auto text = rows.isEmpty() ? QStringLiteral("No devices connected") : rows.join("<br/>");
        if (text != last) {
            last = text;
            publish(text);
        }
    }
};

TraySummary::TraySummary(std::function<void(const QString &)> publish, Observations connections)
    : state(std::make_unique<State>())
{
    state->publish = std::move(publish);
    state->connections = std::move(connections);
}
TraySummary::~TraySummary() = default;

QString TraySummary::model(const QString &id) const
{
    for (const auto &item : std::as_const(state->devices)) {
        const auto device = item.toMap();
        if (device.value("uid") == id)
            return device.value("model", device.value("name")).toString();
    }
    return {};
}

void TraySummary::suspend()
{
    state->batteries.clear();
    state->cables.clear();
    for (const auto &receiver : std::as_const(state->receivers))
        receiver->suspend();
    // Keep attachment identities and confirmed sleeping states. The next
    // inventory will repopulate charge even without a UPower change signal.
    for (auto &entry : state->devices) {
        auto device = entry.toMap();
        device.remove("charge");
        device.remove("battery");
        device.remove("discharging");
        entry = device;
    }
    state->render();
}

void TraySummary::update(const QVariantList &devices, const QVariantList &batteries, bool checkReceivers)
{
    state->devices = devices;
    state->batteries = batteries;
    QMap<QString, std::shared_ptr<Receiver>> current;
    QMap<QString, std::shared_ptr<Cable>> cables;
    for (const auto &item : devices) {
        const auto device = item.toMap();
        if (!device.value("online").toBool() || device.contains("charge"))
            continue;
        const auto unit = device.value("uid").toString();
        const auto instance = device.value("instance").toString();
        const auto info = hardware::traits(device);
        if (info.cable() && info.services.cableBattery && device.value("verified").toBool() && !instance.isEmpty()) {
            auto cable = state->cables.value(unit);
            if (!cable || cable->instance != instance)
                cable = std::make_shared<Cable>(instance, [this] { state->render(); });
            else if (checkReceivers && cable->refresh.isActive())
                cable->refresh.start(0);
            cables.insert(unit, cable);
            continue;
        }
        const auto path = device.value("usbPath").toString();
        if (!headsetBatteryReader(info) || path.isEmpty())
            continue;
        auto receiver = state->receivers.value(unit);
        if (!receiver || receiver->path != path || receiver->instance != instance)
            receiver = std::make_shared<Receiver>(unit, path, instance, [this] { state->render(); });
        else if (receiver->suspended || checkReceivers)
            receiver->requestRefresh(0);
        current.insert(unit, receiver);
    }
    state->cables = std::move(cables);
    state->receivers = std::move(current);
    state->render();
}
} // namespace crosspoint
