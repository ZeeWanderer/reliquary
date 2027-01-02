#include "controller.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QTimer>
#include <utility>
import crosspoint.alerts;

namespace
{
// Superseding an observation invalidates its pending lock query.
// Never wake a desktop service to show a transient notification.
class Notice final : public QObject
{
    QTimer timer;
    QElapsedTimer submitted;
    bool querying = false;
    QString icon;
    quint64 generation = 0;

public:
    explicit Notice(QString path) : icon(std::move(path))
    {
        timer.setSingleShot(true);
        timer.setTimerType(Qt::PreciseTimer);
    }
    bool pending() const { return timer.isActive() || querying; }
    bool recent() const { return submitted.isValid() && submitted.elapsed() <= 86400000; }
    void cancel()
    {
        ++generation;
        querying = false;
        timer.stop();
        timer.disconnect(this);
    }
    void schedule(int delay, const QString &title, const QString &body, int duration,
                  std::function<bool()> current = {})
    {
        cancel();
        connect(&timer, &QTimer::timeout, this, [this, title, body, duration, current] {
            querying = true;
            const auto bus = QDBusConnection::sessionBus();
            auto check = QDBusMessage::createMethodCall("org.freedesktop.ScreenSaver", "/ScreenSaver",
                                                        "org.freedesktop.ScreenSaver", "GetActive");
            check.setAutoStartService(false);
            auto *watch = new QDBusPendingCallWatcher(bus.asyncCall(check, 500), this);
            connect(watch, &QDBusPendingCallWatcher::finished, this,
                    [this, token = generation, title, body, duration, bus, current](QDBusPendingCallWatcher *call) {
                call->deleteLater();
                const QDBusPendingReply<bool> locked = *call;
                if (token != generation)
                    return;
                querying = false;
                if (!locked.isValid() || locked.value() || (current && !current()))
                    return;
                auto message = QDBusMessage::createMethodCall("org.freedesktop.Notifications",
                    "/org/freedesktop/Notifications", "org.freedesktop.Notifications", "Notify");
                message.setAutoStartService(false);
                const QVariantMap hints{{"desktop-entry", "crosspoint"}, {"transient", true}, {"suppress-sound", true}};
                message << QStringLiteral("Crosspoint") << uint(0) << icon << title << body.toHtmlEscaped()
                        << QStringList{} << hints << duration;
                querying = true;
                auto *reply = new QDBusPendingCallWatcher(bus.asyncCall(message, 1200), this);
                connect(reply, &QDBusPendingCallWatcher::finished, this, [this, token](QDBusPendingCallWatcher *result) {
                    result->deleteLater();
                    if (token != generation)
                        return;
                    querying = false;
                    const QDBusPendingReply<uint> id = *result;
                    if (id.isValid() && id.value())
                        submitted.start();
                });
            });
        });
        timer.start(delay);
    }
};

struct Reading {
    int dpi = 0, rate = 0;
    bool surround = false, bypass = false;
    QString equalizer;
    bool operator==(const Reading &) const = default;
};

QString difference(const Reading &was, const Reading &now, const crosspoint::Alerts &options)
{
    if (was == now)
        return {};
    if (now.dpi) {
        QStringList changes;
        if (was.dpi != now.dpi)
            changes << QString::number(now.dpi) + " DPI";
        if (was.rate && now.rate && was.rate != now.rate)
            changes << QString::number(now.rate) + " Hz";
        return changes.join(" · ");
    }
    if (now.bypass)
        return options.surround ? QStringLiteral("Bypass on") : QString{};
    QStringList changes;
    if (options.surround && was.bypass)
        changes << "Bypass off";
    if (options.surround && (was.bypass || was.surround != now.surround))
        changes << (now.surround ? "Surround on" : "Surround off");
    if (options.equalizer && !now.equalizer.isEmpty() && was.equalizer != now.equalizer)
        changes << "EQ " + now.equalizer;
    return changes.join(" · ");
}
struct OutputChange {
    Reading last, baseline;
    std::shared_ptr<Notice> notice;
};
struct Warning {
    int level = 0;
    std::shared_ptr<Notice> notice;
};
} // namespace

struct Controller::Notices {
    QString icon;
    crosspoint::Alerts settings{};
    QMap<QString, OutputChange> outputs;
    QMap<QString, Warning> warnings;
    std::shared_ptr<Notice> requested, cycle;

    void configure(crosspoint::Alerts next)
    {
        outputs.removeIf([&](auto it) {
            return !next.desktop || (it->last.dpi ? !next.dpi :
                settings.surround != next.surround || settings.equalizer != next.equalizer);
        });
        settings = next;
        if (!next.desktop) {
            requested.reset();
            cycle.reset();
        }
        if (!next.desktop || !next.battery)
            warnings.clear();
    }

    void output(const QVariantMap &state, const Controller &owner)
    {
        const bool audio = settings.surround || settings.equalizer;
        if (!settings.desktop || (!settings.dpi && !audio))
            return;
        QSet<QString> present;
        for (auto it = state.cbegin(); it != state.cend(); ++it) {
            const bool mouse = settings.dpi && it.key().endsWith("/appliedDpi");
            if (!mouse && !(audio && it.key().endsWith("/surroundActive")))
                continue;
            const auto id = it.key().section('/', 0, 0);
            if (!state.value(id + "/enabled").toBool() || state.value(id + "/error").toBool())
                continue;
            present.insert(id);
            if (state.value(id + "/busy").toBool()) {
                if (auto found = outputs.find(id); found != outputs.end())
                    found->notice->cancel();
                continue;
            }
            Reading reading;
            if (mouse) {
                reading.dpi = it->toInt();
                reading.rate = state.value(id + "/appliedRate").toInt();
                if (reading.dpi <= 0) {
                    present.remove(id);
                    continue;
                }
            } else {
                reading.surround = it->toBool();
                reading.bypass = state.value(id + "/bypass").toBool();
                reading.equalizer = state.value(id + "/equalizerName").toString();
            }
            auto &change = outputs[id];
            if (!change.notice) {
                change.notice = std::make_shared<Notice>(icon);
                change.last = reading; // First confirmation establishes the baseline.
            } else if (change.last != reading) {
                if (!change.notice->pending())
                    change.baseline = change.last;
                const auto body = difference(change.baseline, reading, settings);
                change.last = reading;
                if (body.isEmpty())
                    change.notice->cancel();
                else
                    change.notice->schedule(mouse ? 1000 : 350,
                                            owner.notificationTitle(id, mouse ? "Mouse" : "Headset"),
                                            body, mouse ? 2000 : 4000);
            }
        }
        outputs.removeIf([&](auto it) { return !present.contains(it.key()); });
    }

    void batteries(const QMap<QString, QVariantMap> &readings)
    {
        warnings.removeIf([&](auto it) {
            const auto reading = readings.value(it.key());
            const int charge = reading.value("charge").toInt();
            if (!reading.value("discharging").toBool() || charge <= 0 || charge > 30)
                it->notice->cancel();
            return !it->notice->pending() && !it->notice->recent();
        });
        for (auto it = readings.cbegin(); it != readings.cend(); ++it) {
            const int charge = it->value("charge").toInt();
            if (!it->value("discharging").toBool() || charge <= 0 || charge > 30)
                continue;
            auto &warning = warnings[it.key()];
            const int level = charge <= 15 ? 2 : 1;
            if (warning.level == level)
                continue;
            warning.level = level;
            warning.notice = std::make_shared<Notice>(icon);
            const auto message = level == 2 ? QStringLiteral("Battery critical") : QStringLiteral("Battery low");
            warning.notice->schedule(0, it->value("name").toString(), message + " · " + QString::number(charge) + "%", -1);
        }
    }
};

void Controller::enableNotifications(const QString &icon)
{
    notices = std::make_shared<Notices>();
    notices->icon = icon;
}
void Controller::configureAlerts(const QJsonObject *index)
{
    const auto labels = index ? index->value("deviceNames").toObject() : QJsonObject{};
    if (deviceNames != labels) {
        deviceNames = labels;
        batteryEvent();
    }
    if (notices)
        notices->configure(index ? crosspoint::Alerts::read(*index) : crosspoint::Alerts{});
}
bool Controller::batteryAlerts() const
{
    return notices && notices->settings.desktop && notices->settings.battery;
}
void Controller::suspendAlerts()
{
    if (!notices)
        return;
    // A pending unlock answer or delayed DPI notice belongs to the old
    // session state. Keep the cooldowns of delivered battery warnings.
    notices->requested.reset();
    notices->cycle.reset();
    notices->outputs.clear();
    notices->batteries({});
}
void Controller::observeOutput(const QVariantMap &report)
{
    observeMice(report);
    if (!suspending && notices)
        notices->output(report, *this);
}
// A deliberate request uses the tray observation, independently of the
// low-battery thresholds. Never open the device or poll on a button press.
void Controller::checkBattery(const QString &id, std::function<bool()> current)
{
    if (suspending || !notices || !notices->settings.desktop || !current || !current())
        return;
    const auto reading = QJsonDocument::fromJson(observations).object().value(id).toObject();
    const auto label = reading.value("presence") == "online" ? reading.value("battery").toString() : QString{};
    const auto title = notificationTitle(id, QStringLiteral("Battery level"));
    if (!notices->requested)
        notices->requested = std::make_shared<Notice>(notices->icon);
    notices->requested->schedule(0, title, label.isEmpty() ? QStringLiteral("Charge unavailable") : label, 3000,
        [this, id, reading, current=std::move(current)] {
            // The source can go offline during the asynchronous lock query.
            return current() && QJsonDocument::fromJson(observations).object().value(id).toObject() == reading;
        });
}
void Controller::reportCycleFailure(const QString &expected, const QString &reason)
{
    if (expected != active()) return;
    emit cycleFailed(reason);
    if (suspending || !notices || !notices->settings.desktop) return;
    if (!notices->cycle) notices->cycle = std::make_shared<Notice>(notices->icon);
    notices->cycle->schedule(0, "Profile Cycle", reason, 4000,
        [this,expected] { return active() == expected; });
}

void Controller::observeCharge(const QMap<QString, QVariantMap> &readings)
{
    if (!suspending && batteryAlerts())
        notices->batteries(readings);
}
