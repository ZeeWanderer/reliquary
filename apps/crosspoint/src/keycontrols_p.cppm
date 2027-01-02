module;
#include <QFileInfo>
#include <QJsonObject>
#include <QSet>
#include <QVariantMap>
#include <atomic>
#include <memory>
#include <optional>
#include <utility>

module crosspoint.output:keycontrols_p;
import crosspoint.hid;
import crosspoint.hidpp;
import crosspoint.effects;
import crosspoint.devices;
import crosspoint.keycontrols;
import crosspoint.profiles;

namespace crosspoint
{
struct KeyboardTarget {
    QString path, route;
    KeyLayout layout = KeyLayout::US;
};

KeyboardTarget keyboardEndpoint(const QString &id, bool needsLayout = false, const QString &expected = {})
{
    const auto unit = controlDevice("/sys/bus/hid/devices", id, expected);
    const auto info = hardware::traits(unit);
    if (info.kind != hardware::Kind::Keyboard ||
        (needsLayout ? !info.services.gameMode || keyboardLayoutPending(unit) : !info.services.assignments))
        return {};
    return {unit.value("endpoint").toString(), unit.value("route", id).toString(),
            keyLayout(unit.value("keyboardLayout").toInt())};
}

// A separate descriptor queues notifications while the serialized command
// channel is consuming replies. Losing this channel leaves a manual reading.
struct KeyboardListener {
    int feature = 0;
    std::shared_ptr<Hid> channel;

    enum class Reading { Current, Changed, Expired };
    Reading checkRow(const fnRow::State &state) const
    {
        bool changed = false;
        const auto result = hidpp::clearPending(channel->descriptor(), channel->address(), [&](const QByteArray &packet) {
            changed |= fnRow::invalidates(packet, channel->address(), feature, state);
            return false;
        });
        if (result != hidpp::Readiness::Ready)
            return Reading::Expired;
        return changed ? Reading::Changed : Reading::Current;
    }

    void open(const KeyboardTarget &target, const Hid &writer, int index)
    {
        try {
            auto events = std::make_shared<Hid>(target.path, Hid::Model::ProXTkl, target.route);
            if (events->address() == writer.address() && events->attached()) {
                feature = index;
                channel = std::move(events);
            }
        } catch (const QString &) {
            // The command channel independently verifies the reading.
        }
    }
};

struct FunctionJob {
    QString id;
    std::optional<fnRow::Change> change;
    std::shared_ptr<std::atomic_bool> cancelled;
    QString error;
    std::optional<fnRow::State> sample;
    QString endpoint, route;
    KeyboardListener listener;

    void run()
    {
        try {
            if (*cancelled)
                return;
            const auto target = keyboardEndpoint(id, false, endpoint);
            const auto &current = target.path;
            if (current.isEmpty())
                throw QStringLiteral("Wake or reconnect this keyboard, then refresh.");
            if (change && (current != endpoint || target.route != route))
                throw QStringLiteral("Keyboard reconnected. Refresh before changing the Fn row.");
            endpoint = current;
            route = target.route;
            if (*cancelled)
                return;
            Hid device(endpoint, Hid::Model::ProXTkl, route);
            sample = fnRow::transfer([&](int index, int fn, const QByteArray &data, int timeout) {
                if (*cancelled)
                    throw QStringLiteral("Cancelled");
                if (index && !fn && !listener.channel)
                    listener.open(target, device, index);
                return device.request(index, fn, data, timeout);
            }, [&] { return !*cancelled && device.attached(); }, change, [&]() -> std::optional<fnRow::State> {
                if (*cancelled || (!device.interrupted() && !device.timedOut()))
                    return {};
                try {
                    const auto next = keyboardEndpoint(id, false, endpoint);
                    if (next.path != endpoint || next.route != route || *cancelled)
                        return {};
                    Hid fresh(endpoint, Hid::Model::ProXTkl, route);
                    if (fresh.address() != device.address())
                        return {};
                    listener = {};
                    const auto observed = fnRow::readCurrent([&](int i, int f, const QByteArray &data, int timeout) {
                        if (i)
                            listener.open(next, fresh, i);
                        return fresh.request(i, f, data, timeout);
                    });
                    if (!*cancelled && fresh.attached())
                        return observed;
                } catch (const QString &) {
                    // Missing identity or readback leaves the change unconfirmed.
                }
                return {};
            }, [&] {
                return !listener.channel || listener.checkRow(change->previous) == KeyboardListener::Reading::Current;
            });
        } catch (const QString &message) {
            error = message;
        }
    }
};

struct ModeUpdate {
    QString endpoint;
    QSet<QString> keys;
    KeyLayout layout;
    bool operator==(const ModeUpdate &) const = default;
};

// Run on the same serialized worker as HID lighting. A check never writes.
// Check the approved grant before starting, then check for a newer foreground
// profile or revocation just before dispatching the only mutating command.
struct ModeJob {
    QString id;
    ProfileSnapshot inputs;
    bool check;
    std::shared_ptr<std::atomic_bool> cancelled;
    std::optional<ModeUpdate> previous;
    QString error;
    bool absent = false, detached = false;
    std::optional<ModeUpdate> applied;
    std::optional<gameMode::State> sample;
    gameMode::Transfer transfer;
    bool observe = false;
    KeyboardListener listener;

    void run()
    {
        try {
            if (*cancelled)
                return;
            std::optional<QSet<QString>> keys;
            if (!check) {
                if (!gameModeSettings(inputs.index()).contains(id))
                    throw QStringLiteral("Cannot confirm Game Mode access.");
                const auto layers = inputs.layers(id);
                if (!layers)
                    throw QStringLiteral("Cannot read the active Game Mode settings.");
                keys = gameMode::selection(id, layers->base, layers->active);
            }
            const auto target = keyboardEndpoint(id, true);
            const auto &[endpoint, route, layout] = target;
            if (endpoint.isEmpty()) {
                absent = true;
                throw QStringLiteral("Wake or reconnect this keyboard, then retry.");
            }
            if (keys && previous && *previous == ModeUpdate{endpoint, *keys, layout})
                return;
            if (*cancelled)
                return;
            Hid device(endpoint, Hid::Model::ProXTkl, route);
            try {
                sample = transfer.run([&](int index, int fn, const QByteArray &data, int timeout) {
                    return device.request(index, fn, data, timeout);
                }, *cancelled, [&] { return device.attached(); }, keys, layout, [&](int index) {
                    if (observe)
                        listener.open(target, device, index);
                });
            } catch (const QString &) {
                // A read can fail before the next attachment check.
                detached = !device.attached();
                throw;
            }
            if (keys)
                applied = ModeUpdate{endpoint, *keys, layout};
        } catch (const QString &message) {
            error = message;
        }
    }
};
}
