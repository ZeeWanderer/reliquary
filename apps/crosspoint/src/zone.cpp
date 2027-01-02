module;
#include <QByteArray>
#include <QMap>
#include <QList>
#include <QString>
#include <optional>
#include <utility>

module crosspoint.zone;
import :packets_p;
import crosspoint.effects;
import crosspoint.hidpp;

namespace crosspoint::zone
{
namespace
{
constexpr int breathe = 0x0a, cycle = 0x15, wave = 0x16, ripple = 0x17;

struct Control {
    int mode, events;
};

Control control(const hidpp::Request &request, int rgb)
{
    const auto reply = request(rgb, 5, {});
    if (reply.size() != 16)
        throw QStringLiteral("Cannot confirm keyboard lighting control.");
    return {quint8(reply[1]), quint8(reply[2])};
}

QByteArray unit(const hidpp::Request &request)
{
    const int info = hidpp::feature(request, 3, 4);
    return hidpp::deviceInfo(request, info, hidpp::Model::ProXTkl, {});
}
} // namespace

std::optional<Effect> effect(const Lighting &lights, bool overlay, bool unlocked)
{
    // Independent firmware clocks drift. Linked presets share the
    // resident's monotonic frame clock on both USB and LIGHTSPEED.
    if (overlay || lights.synchronized || lights.saving || lights.mode != "off" || !lights.painted.isEmpty() ||
        lights.brightness < 1 || lights.brightness > 100)
        return {};
    QByteArray data(10, 0);
    if (lights.pattern == "keyboardRipple") {
        // The keyboard reacts locally. No key listener, press color, or
        // host fade duration participates in this effect.
        if (!unlocked || !rippleStep.contains(lights.period) ||
            lights.rest.isEmpty() || lights.rest.first().size() != 3)
            return {};
        data.replace(0, 3, lights.rest.first());
        data[3] = char(lights.saturation);
        data[7] = char(lights.period);
        return Effect{ripple, data};
    }
    if (!lights.animated() || !cyclePeriod.contains(lights.period))
        return {};
    if (lights.pattern == "breathe" && lights.breathColor.size() == 3) {
        data.replace(0, 3, lights.breathColor);
        data[3] = char(lights.period >> 8);
        data[4] = char(lights.period);
        data[6] = char(lights.brightness);
        return Effect{breathe, data};
    }
    // A cycle has no direction byte. Preserve reverse cycles on the host.
    if (lights.pattern != "wave" && (lights.pattern != "cycle" || lights.reverse))
        return {};
    data[1] = char(lights.saturation);
    data[6] = char(lights.period >> 8);
    data[7] = char(lights.period);
    data[8] = char(lights.brightness);
    if (lights.pattern == "wave")
        data[9] = char(lights.direction);
    return Effect{lights.pattern == "wave" ? wave : cycle, data};
}

void Session::prepare(const hidpp::Request &request)
{
    identity = unit(request);
    const auto zones = hidpp::resolve(request, 0x8071);
    const auto lamps = hidpp::resolve(request, 0x8081);
    rgb = zones.index;
    keys = lamps.index;
    supportsEffects = zones.version == 3 && lamps.version == 2;
    if (rgb == keys || !request(rgb, 0, QByteArray::fromHex("000100")).startsWith(QByteArray::fromHex("00010001")))
        throw QStringLiteral("Static lighting is unavailable.");
    mask.clear();
    for (int page = 0; page < 3; ++page) {
        const auto reply = request(keys, 0, QByteArray(1, 0) + char(page));
        if (reply.size() != 16)
            throw QStringLiteral("Incomplete keyboard layout.");
        mask += reply.mid(2);
    }
}

void Session::inspect(const hidpp::Request &request)
{
    inspected = true;
    // One primary zone on the PRO X TKL. Unrecognized layouts and
    // ambiguous or missing effects stay on the per-key path.
    const auto zones = hidpp::lightingZones(request, rgb, 1);
    if (zones.size() != 1 || zones.first().location != 1)
        return;
    const auto &effects = zones.first().effects;
    QMap<int, int> table;
    for (int i = 0; i < effects.size(); ++i) {
        const int id = effects[i];
        if (table.contains(id))
            return;
        table.insert(id, i);
    }
    if (table.value(1, -1) == 1)
        indices = std::move(table);
}

void Session::verify(const hidpp::Request &request) const
{
    if (unit(request) != identity || hidpp::resolve(request, 0x8071).index != rgb)
        throw QStringLiteral("The keyboard changed. Reconnect and try again.");
}

bool Session::suspend(Loss cause)
{
    if (cause == Loss::SilentRead) {
        // A quiet getter can precede the first claim or interrupt an
        // existing one. Retain the latter so Stop can still verify it.
        // A lost claim, color or release reply has its own recovery path.
        if (pending != Pending::None)
            return false;
        current.clear();
        sent.clear();
        return true;
    }
    if (!sleepingUnit.isEmpty())
        return true;
    // A lost color packet does not undo a previously confirmed claim.
    // Only an observed link change can discard an unfinished frame here.
    const bool redraw = cause == Loss::RadioChange && (pending == Pending::Colors || pending == Pending::Delta);
    if (!claimed || (pending != Pending::None && !redraw))
        return false;
    // Keep only the identity behind a confirmed software session. The
    // receiver can retain mode 3 while all its lamps and tables reset.
    const auto previous = identity;
    const int subscription = events;
    *this = Session{};
    sleepingUnit = previous;
    events = subscription;
    return true;
}

bool Session::restore(const hidpp::Request &request)
{
    sleepingUnit.clear();
    if (!claimed)
        return false;
    verify(request);
    const auto [mode, subscription] = control(request, rgb);
    if (mode == 3 && events >= 0 && subscription != events) {
        *this = {};
        throw QStringLiteral("Keyboard lighting control changed. Check for other lighting software.");
    }
    const bool releasing = mode == 3 && pending != Pending::Release;
    const bool confirmed = releasing && events >= 0;
    if (releasing) {
        // A missing acknowledgement can mean that release already took
        // effect. A later cleanup may confirm it, but must not replay it.
        pending = Pending::Release;
        request(rgb, 5, QByteArray::fromHex("010000"));
        if (control(request, rgb).mode != 0)
            throw QStringLiteral("Keyboard control was not released.");
    } else if (mode != 0) {
        throw QStringLiteral("Could not verify keyboard lighting ownership.");
    }
    *this = Session{};
    return confirmed;
}

bool Session::display(const hidpp::Request &request, const Frame &frame, const std::optional<Effect> &effect,
                      Options options)
{
    if (pending == Pending::Release)
        throw QStringLiteral("Keyboard control is still being released.");
    if (pending != Pending::None)
        throw QStringLiteral("Incomplete lighting update. Release the keyboard before trying again.");
    if (!claimed) {
        prepare(request);
        if (!sleepingUnit.isEmpty() && identity != sleepingUnit)
            throw QStringLiteral("The keyboard changed. Reconnect and try again.");
    } else if (options.redraw || options.wake || waking) {
        // A surviving node does not certify that the feature table and
        // lamp layout survived. Keep the old claim until all reads pass.
        // A silent read may be followed by a new profile before a timer
        // fires. The wake belongs to this unit, independent of the frame.
        waking |= options.wake;
        Session fresh;
        fresh.prepare(request);
        if (identity != fresh.identity || rgb != fresh.rgb || keys != fresh.keys) {
            *this = {};
            throw QStringLiteral("The keyboard changed. Reconnect and try again.");
        }
        fresh.claimed = true;
        fresh.waking = waking;
        fresh.events = events;
        *this = std::move(fresh);
    }
    // The extra buttons occupy sparse addresses in a separate bitmap
    // page. Keep the full logical baseline for unchanged(), but only
    // encode lights advertised on this attachment. A wake resets both.
    Frame available = frame;
    for (const auto &lamp : controlLamps()) {
        if (!supportsEffects || !(quint8(mask[lamp.zone / 8]) & (1 << (lamp.zone % 8))))
            available.remove(lamp.zone);
    }
    if (available.isEmpty())
        throw QStringLiteral("Empty lighting frame.");
    for (auto it = available.cbegin(); it != available.cend(); ++it) {
        const int zone = lampAddress(options.layout, it.key());
        if (zone != it.key() && frame.contains(zone))
            throw QStringLiteral("Conflicting keyboard lamp addresses.");
        if (zone < 1 || zone > 255 || zone / 8 >= mask.size() || !(quint8(mask[zone / 8]) & (1 << (zone % 8))))
            throw QStringLiteral("Unsupported keyboard layout.");
        if (it.value().size() != 3)
            throw QStringLiteral("Invalid lamp color.");
    }
    if (effect && supportsEffects && !inspected)
        inspect(request);
    QByteArray command;
    if (effect && indices.contains(effect->id) && effect->parameters.size() == 10 &&
        (effect->id == breathe || effect->id == cycle || effect->id == wave || effect->id == ripple))
        command = QByteArray(1, 0) + char(indices.value(effect->id)) + effect->parameters + char(1);
    if (!claimed || options.refresh || options.redraw || waking || command != current)
        verify(request);
    const auto [mode, subscription] = control(request, rgb);
    // A verified wake can reset volatile control on the same keyboard.
    // A timeout or an ordinary redraw alone cannot establish that.
    if (waking && mode == 0)
        claimed = false;
    waking = false;
    if (!sleepingUnit.isEmpty() && mode == 3) {
        claimed = true;
    } else if (!claimed && options.resumeRadio && supportsEffects && mode == 3 && subscription == 0) {
        // The powered keyboard can outlive the receiver node. Like G HUB,
        // skip SET on a retained software mode. Only accept our event
        // flags after the live device, layout and feature checks above.
        claimed = true;
        events = subscription;
    }
    sleepingUnit.clear();
    if (!claimed) {
        if (mode != 0)
            throw QStringLiteral("Another application controls the keyboard lighting.");
        claimed = true;
        pending = Pending::Claim;
        // The only change to ownership is volatile software control.
        request(rgb, 5, QByteArray::fromHex("010300"));
        const auto confirmed = control(request, rgb);
        if (confirmed.mode != 3)
            throw QStringLiteral("Keyboard did not grant lighting control.");
        events = confirmed.events;
        pending = Pending::None;
    } else if (mode != 3 || subscription != events) {
        *this = Session{};
        throw QStringLiteral("Keyboard lighting control ended.");
    }
    if (!command.isEmpty()) {
        if (command != current) {
            pending = Pending::Colors;
            request(rgb, 1, command);
            current = command;
            sent.clear();
        }
        pending = Pending::None;
        return true;
    }
    if (sentLayout != options.layout) {
        sentLayout = options.layout;
        sent.clear();
    }
    if (sent != frame) {
        const bool reset = sent.isEmpty();
        const auto reports = packets(available, sent, options.packed && supportsEffects, options.layout);
        if (reports.isEmpty()) {
            sent = frame;
            return false;
        }
        pending = reset ? Pending::Colors : Pending::Delta;
        // On the v3/v2 pair, 8081 can present the whole frame directly.
        // A static 8071 fill is visible immediately, including on lamps
        // deliberately left dark. Keep the old reset for other versions
        // and when cancelling a running firmware effect.
        if (reset && (!supportsEffects || !current.isEmpty())) {
            request(rgb, 1, QByteArray::fromHex("0001") + QByteArray(10, 0) + char(1));
            current.clear();
        }
        // A delta is relative to the last committed frame. Never retry a
        // partial frame, even if the missing reply was only the final one.
        for (const auto &report : reports)
            request(keys, report.function, report.data);
        request(keys, 7, {});
        sent = frame;
    }
    pending = Pending::None;
    return false;
}
} // namespace crosspoint::zone
