module;
#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QString>
#include <algorithm>
#include <functional>

module crosspoint.mouse;
import crosspoint.hidpp;
import crosspoint.mousebuttons;

namespace crosspoint::mouse
{
using hidpp::feature;
using hidpp::readDpi;
using hidpp::validDpi;

int buttons(QByteArrayView packet, int address, int feature, int mode)
{
    // A paired child also delivers ordinary mouse reports. Their button
    // and motion bytes can look like an address, feature and command.
    if (packet.size() < 4 || (packet[0] != 0x10 && packet[0] != 0x11) || quint8(packet[1]) != address)
        return Ignore;
    if (hidpp::radioChanged(packet, address))
        return Lost;
    if (mode && quint8(packet[2]) == mode && packet[0] == 0x11 && packet.size() == 20) {
        // The listener also receives replies to our own setup requests.
        // Confirm a mode write or an onboard read on the worker before
        // dropping a held button. A normal software-mode read ends here.
        const int command = quint8(packet[3]);
        const int function = command >> 4;
        if ((command & 15) && (function == 1 || (function == 2 && packet[4] == 1)))
            return RecheckMode;
    }
    if (quint8(packet[2]) != feature || packet[3] != 0)
        return Ignore;
    if (packet.size() != 20 || packet[0] != 0x11)
        return Lost;
    return ((quint8(packet[4]) << 8) | quint8(packet[5])) & mousebuttons::available;
}

int WheelReader::consume(QByteArrayView packet, int address)
{
    if (packet.size() < 3 || (packet[0] != 0x10 && packet[0] != 0x11) ||
        quint8(packet[1]) != address || (address != 0xff && (address < 1 || address > 6)))
        return 0;
    if (hidpp::radioChanged(packet, address))
        return Lost;
    if (!index || quint8(packet[2]) != index)
        return 0;
    if (packet.size() != (packet[0] == 0x10 ? 7 : 20) || multiplier < 1 || multiplier > 255)
        return Lost;
    // The reader arms after the initial F1 readback. Every subsequent
    // SetWheelMode reply is external, regardless of its software ID.
    const int command = quint8(packet[3]);
    if ((command >> 4) == 2 || ((command >> 4) == 1 && (command & 15) && !(packet[4] & 1)))
        return Lost;
    if (command) // Other solicited replies and ratchet notifications.
        return 0;
    const int flags = quint8(packet[4]);
    if (flags & 0xe0)
        return Lost;
    // 2121 v0 delta already covers all periods in the low nibble.
    const int delta = qint16((quint8(packet[5]) << 8) | quint8(packet[6]));
    const bool highResolution = flags & 0x10;
    if (!highResolution || delta * remainder < 0)
        reset();
    const int units = highResolution ? multiplier : 1;
    const int total = remainder + delta;
    remainder = total % units;
    // Do not queue unbounded actions or replay a dropped burst later.
    return std::clamp(total / units, -32, 32);
}

namespace
{
// The 8110 mask uses physical slots. Preserve the original bytes for
// every control that passes through, including both primary buttons.
QByteArray buttonMap(QByteArray binding, int assigned)
{
    for (const auto &button : mousebuttons::controls)
        if (assigned & button.bit())
            binding[button.slot] = 0;
    return binding;
}

void setDpi(const Request &request, int sensor, int value)
{
    request(sensor, 3, QByteArray(1, 0) + char(value >> 8) + char(value));
    if (readDpi(request, sensor) != value)
        throw QStringLiteral("The sensor did not confirm the requested DPI.");
}

int wheelMode(const Request &request, int index)
{
    const auto reply = request(index, 1, {});
    if (reply.size() != 16)
        throw QStringLiteral("Incomplete scroll wheel mode.");
    return quint8(reply[0]);
}

QByteArray activeSector(const Request &request, int index)
{
    const auto reply = request(index, 4, {});
    if (reply.size() != 16 || !hidpp::validProfileSector(QByteArrayView(reply).first(2), hidpp::Model::G502X))
        throw QStringLiteral("Cannot confirm the active mouse slot.");
    return reply.left(2);
}

void setWheelMode(const Request &request, int index, int target)
{
    request(index, 2, QByteArray(1, char(target)));
    if (wheelMode(request, index) != target)
        throw QStringLiteral("The mouse did not confirm the scroll wheel mode.");
}

int readPeriod(const Request &request, int index)
{
    const auto reply = request(index, 1, {});
    if (reply.size() != 16)
        throw QStringLiteral("Cannot read the mouse report interval.");
    return quint8(reply[0]);
}

QByteArray readMap(const Request &request, int index)
{
    const auto reply = request(index, 3, {});
    if (reply.size() != 16)
        throw QStringLiteral("Cannot read the mouse button map.");
    return reply.left(mousebuttons::slotCount);
}
} // namespace

int Session::sensor(const Request &request, const QByteArray &paired)
{
    const auto current = hidpp::deviceInfo(request, feature(request, 0x0003, 4), hidpp::Model::G502X, paired).mid(1, 4);
    if (!unit.isEmpty() && current != unit)
        throw QStringLiteral("The mouse changed. Reconnect and try again.");
    unit = current;
    return feature(request, 0x2201, 2);
}

int Session::confirmAfterSilence(const Request &request, const QByteArray &paired)
{
    if (!canWaitForReply())
        throw QStringLiteral("No confirmed mouse session to resume.");
    const int index = sensor(request, paired);
    // Silence alone cannot authorize taking control back from another
    // writer. A real radio or system wake has separate reset rules.
    const bool unchanged = readDpi(request, index) == last &&
        (control != Control::Software ||
         (request(mode, 2, {}).startsWith(char(2)) &&
          (!wheelIndex || wheelMode(request, wheelIndex) == (previousWheel | 1))));
    if (!unchanged) {
        *this = {};
        throw QStringLiteral("Mouse settings changed while waiting. Check the device before restarting control.");
    }
    if (control == Control::Software)
        checkSettings(request);
    return index;
}

void Session::apply(const Request &request, int dpi, int hz, const QByteArray &paired, int assigned, bool wheel,
                    Update update)
{
    if (!validDpi(dpi) || (hz && hz != 125 && hz != 250 && hz != 500 && hz != 1000))
        throw QStringLiteral("Unsupported mouse sensitivity or report rate.");
    if (assigned & ~mousebuttons::available)
        throw QStringLiteral("Unsupported mouse button assignment.");
    const bool waking = update != Update::Edit;
    const bool silent = update == Update::AfterSilence;
    if (!waking && !needs(dpi, hz, assigned, wheel))
        return;
    // A retained session may have lost a reply during rollback. Its cached
    // speed and map cannot confirm a fresh grant, even for identical settings.
    if (recovering && !silent)
        restore(request, paired);
    const int index = silent ? confirmAfterSilence(request, paired) : sensor(request, paired);
    if (update == Update::Wake && control == Control::Software) {
        // A surviving software mode does not prove the volatile settings
        // survived. Check the interval and map again and re-arm reports.
        if (checkMode(request, true) == 2) {
            checkSettings(request, true);
            readRates(request);
        }
    }
    if (!acquired()) {
        if (!request(index, 1, {}).startsWith(QByteArray::fromHex("000064e0326400")))
            throw QStringLiteral("Unsupported sensor range.");
        original = readDpi(request, index);
    } else if (update == Update::Wake) {
        const int actual = readDpi(request, index);
        // Preserve the original if our DPI survived. Otherwise a reset
        // in DPI-only mode gives Stop a fresh hardware baseline.
        if (control == Control::Idle && actual != last)
            original = actual;
        last = actual;
    }
    recovering = true;
    int candidate = 0;
    if (hz && wheel && !wheelIndex) {
        // Refuse a competing owner before changing the active profile.
        candidate = feature(request, 0x2121, 0);
        const auto caps = request(candidate, 0, {});
        if (caps.size() != 16 || !caps[0])
            throw QStringLiteral("Unsupported scroll wheel resolution.");
        multiplier = quint8(caps[0]);
        previousWheel = wheelMode(request, candidate);
        if (previousWheel & 1)
            throw QStringLiteral("Scroll wheel control is already in use.");
    }
    if (hz) {
        if (control == Control::Software && !waking) {
            checkMode(request);
            // A stage press alone needs no extra map or interval round trip.
            if (assigned != diverted || effectiveRate(hz) != reportRate() || wheel != bool(wheelIndex))
                checkSettings(request);
        }
        if (!wheel)
            releaseWheel(request);
        if (control == Control::Idle)
            start(request);
        setRate(request, hz);
        setButtons(request, assigned, update);
    } else if (control != Control::Idle) {
        const auto failure = stop(request);
        if (!failure.isEmpty())
            throw failure;
        // Capture the speed selected by the onboard slot before the first
        // DPI-only write. A retry must recognize a later manual change.
        last = readDpi(request, index);
        modeReset = false;
    }
    // Either mode change can reset the sensor, even at the original DPI.
    // A timed-out write may have reached the mouse. Recover either value.
    pending = dpi;
    if (modeReset || dpi != (last ? last : original))
        setDpi(request, index, dpi);
    last = dpi;
    pending = 0;
    if (control == Control::Returning) {
        control = Control::Idle;
        returningFrom.clear();
    }
    if (candidate) {
        // The mode switch may reset device state. Claim only the target
        // bit, and keep the rollback obligation even if F2 times out.
        if (wheelMode(request, candidate) != previousWheel)
            throw QStringLiteral("Scroll wheel mode changed during setup.");
        wheelIndex = candidate;
        setWheelMode(request, wheelIndex, previousWheel | 1);
    } else if (wheelIndex && wheelMode(request, wheelIndex) != (previousWheel | 1)) {
        wheelIndex = 0;
        throw QStringLiteral("Scroll wheel control ended.");
    }
    modeReset = recovering = false;
}

void Session::confirmSoftware(const Request &request, const QByteArray &paired)
{
    if (control != Control::Software)
        throw QStringLiteral("Software mode is not active.");
    sensor(request, paired);
    checkMode(request);
    checkSettings(request);
}

void Session::confirmWheel(const Request &request, const QByteArray &paired)
{
    if (!wheelFeature())
        throw QStringLiteral("Scroll wheel control is not active.");
    confirmSoftware(request, paired);
    if (wheelMode(request, wheelIndex) != (previousWheel | 1)) {
        wheelIndex = 0;
        throw QStringLiteral("Scroll wheel mode changed while starting. Check for other mouse software.");
    }
}

void Session::releaseWheel(const Request &request)
{
    if (!wheelIndex)
        return;
    // Yield to changes in any bit. 2121 has no owner token, so a second
    // writer setting the identical byte is indistinguishable on readback.
    if (wheelMode(request, wheelIndex) == (previousWheel | 1))
        setWheelMode(request, wheelIndex, previousWheel);
    wheelIndex = 0;
}

void Session::restore(const Request &request, const QByteArray &paired, Restore policy)
{
    try {
        restoreOnce(request, paired);
    } catch (const QString &) {
        // Stop has a worker recovery path. On Quit this descriptor is our
        // last opportunity to verify a lost reply before the owner exits.
        if (policy != Restore::Shutdown || !acquired())
            throw;
        restoreOnce(request, paired);
    }
}

void Session::restoreOnce(const Request &request, const QByteArray &paired)
{
    if (!acquired())
        return;
    recovering = true;
    const int index = sensor(request, paired);
    // Only a confirmed return to the saved slot allows a sensor write.
    // An unrelated notification error can still be reported afterwards.
    const auto failure = stop(request);
    const int actual = readDpi(request, index);
    if (modeReset) {
        last = actual;
        pending = 0;
        modeReset = false;
    }
    if (actual != original && (actual == last || actual == pending)) {
        pending = original;
        setDpi(request, index, original);
    }
    if (!failure.isEmpty())
        throw failure;
    *this = {};
}

void Session::start(const Request &request)
{
    mode = feature(request, 0x8100, 0);
    rate = feature(request, 0x8060, 0);
    mapping = feature(request, 0x8110, 0);
    if (request(mode, 2, {})[0] != 1)
        throw QStringLiteral("Software control is already in use.");
    slot = activeSector(request, mode);
    previousRate = readPeriod(request, rate);
    readRates(request);
    if (request(mapping, 0, {})[0] != mousebuttons::slotCount)
        throw QStringLiteral("Unsupported mouse configuration.");
    previousMap = readMap(request, mapping);
    if (!previousMap.startsWith(QByteArray::fromHex("0102")))
        throw QStringLiteral("Custom primary mouse bindings detected. Use DPI only.");

    control = Control::Software;
    modeReset = true;
    request(mode, 1, QByteArray(1, 2));
    if (request(mode, 2, {})[0] != 2)
        throw QStringLiteral("Software mode was refused.");
}

int Session::checkMode(const Request &request, bool waking)
{
    const auto reply = request(mode, 2, {});
    if (reply.size() != 16 || (reply[0] != 1 && reply[0] != 2))
        throw QStringLiteral("Cannot confirm the mouse control mode.");
    if (waking && wheelIndex) {
        // A verified wake can reset just the diversion bit. If scrolling
        // is still assigned, repeat the normal capability and ownership checks.
        const int wheel = wheelMode(request, wheelIndex);
        if (wheel == previousWheel)
            wheelIndex = 0;
        else if (wheel != (previousWheel | 1)) {
            *this = {};
            throw QStringLiteral("Scroll wheel mode changed while disconnected. Check for other mouse software.");
        }
    }
    // A confirmed wake can return to the original onboard profile. A
    // different profile or an unsolicited mode change ends this grant.
    if (reply[0] == 1 && control == Control::Software) {
        recovering = true;
        releaseWheel(request);
        const bool reset = waking && request(mode, 4, {}).left(2) == slot &&
                           readPeriod(request, rate) == previousRate &&
                           readMap(request, mapping) == previousMap;
        const auto identity = unit;
        *this = {};
        unit = identity;
        if (reset)
            return 1;
        throw QStringLiteral("The mouse returned to onboard mode. Select “Use hardware”, then “Apply DPI” to resume.");
    }
    return reply[0];
}

QByteArray Session::checkSettings(const Request &request, bool waking)
{
    // 8100 reports the mode, not who owns it. An interrupted SET permits
    // only its precise target or the last confirmed value. A verified wake
    // may also have independently reset either field to its starting value.
    const auto current = readMap(request, mapping);
    const int period = readPeriod(request, rate);
    const bool pendingMap = pendingButtons >= 0 && current == buttonMap(previousMap, pendingButtons);
    const bool resetMap = waking && current == previousMap;
    if ((!pendingMap && !resetMap && current != buttonMap(previousMap, diverted)) ||
        (period != (interval ? interval : previousRate) &&
         !(pendingInterval && period == pendingInterval) && !(waking && period == previousRate))) {
        *this = {};
        throw QStringLiteral("Mouse settings changed. Stopped without restoring the previous profile.");
    }
    if (pendingMap)
        diverted = pendingButtons;
    else if (resetMap)
        diverted = 0;
    interval = period;
    pendingButtons = -1;
    pendingInterval = 0;
    return current;
}

void Session::setButtons(const Request &request, int assigned, Update update)
{
    if (listening && assigned == diverted && update == Update::Edit)
        return;
    const auto binding = buttonMap(previousMap, assigned);
    const auto current = listening ? buttonMap(previousMap, diverted) : readMap(request, mapping);
    if (current != binding) {
        pendingButtons = assigned;
        request(mapping, 4, binding);
        if (readMap(request, mapping) != binding)
            throw QStringLiteral("The mouse rejected software button control.");
        pendingButtons = -1;
    }
    diverted = assigned;
    if (!listening || update != Update::Edit) {
        listening = true;
        request(mapping, 1, {});
    }
}

void Session::readRates(const Request &request)
{
    // HID++ 8060 advertises one bit per interval in milliseconds. Intersect
    // with the profile choices and require a restorable starting interval.
    const auto reply = request(rate, 0, {});
    if (reply.size() != 16)
        throw QStringLiteral("Cannot read the supported mouse report rates.");
    rates.clear();
    for (int ms : {8, 4, 2, 1})
        if (quint8(reply[0]) & (1 << (ms - 1)))
            rates.append(1000 / ms);
    if (!previousRate || !rates.contains(1000 / previousRate))
        throw QStringLiteral("The starting mouse report rate cannot be restored.");
}

int Session::effectiveRate(int hz) const
{
    if (control != Control::Software || !hz || rates.contains(hz))
        return hz;
    // Do not carry a different profile's rate into this profile.
    return 1000 / previousRate;
}

void Session::setRate(const Request &request, int hz)
{
    const int ms = 1000 / effectiveRate(hz);
    if ((interval ? interval : readPeriod(request, rate)) != ms) {
        pendingInterval = ms;
        request(rate, 2, QByteArray(1, char(ms)));
        if (readPeriod(request, rate) != ms)
            throw QStringLiteral("The mouse did not confirm the report rate.");
        pendingInterval = 0;
    }
    interval = ms;
}

QString Session::stop(const Request &request)
{
    if (control == Control::Idle)
        return {};
    const int current = checkMode(request);
    const auto relinquish = [this] {
        *this = {};
        throw QStringLiteral("Mouse settings changed during restoration. Check the active profile.");
    };
    if (current == 2 && !returningFrom.isEmpty())
        relinquish();
    // A failure to end button notifications must never skip the
    // independent attempt to restore the physical profile.
    QString failure;
    auto attempt = [&failure](auto action) {
        try {
            action();
        } catch (const QString &why) {
            failure = why;
        }
    };
    const auto endReports = [&] {
        attempt([&] { releaseWheel(request); });
        if (listening)
            attempt([&] {
                request(mapping, 2, {});
                listening = false;
            });
    };
    QString modeError;
    if (current == 2) {
        const auto binding = checkSettings(request);
        endReports();
        attempt([&] {
            if (binding != previousMap) {
                pendingButtons = 0;
                request(mapping, 4, previousMap);
            }
        });
        attempt([&] {
            if (interval != previousRate) {
                readRates(request);
                pendingInterval = previousRate;
                request(rate, 2, QByteArray(1, char(previousRate)));
            }
        });
        if (checkMode(request) != 2)
            relinquish();
        // Even with a lost acknowledgement the switch may have taken
        // effect. Observe its reset slot now, before yielding to a retry.
        control = Control::Returning;
        modeReset = true;
        try {
            request(mode, 1, QByteArray(1, 1));
        } catch (const QString &error) {
            modeError = error;
        }
        if (checkMode(request) != 1)
            throw QStringLiteral("The mouse did not return to onboard mode.");
    }
    // A lost selection reply allows only the observed starting sector or
    // the requested one. Another selection ends our right to change DPI.
    const auto active = activeSector(request, mode);
    if (!modeError.isEmpty()) {
        returningFrom = active;
        throw modeError;
    }
    if (active != slot) {
        // A retry without an observed reset slot cannot claim this one.
        if (current == 1 && active != returningFrom)
            relinquish();
        returningFrom = active;
        request(mode, 3, slot);
    }
    returningFrom = slot;
    if (checkMode(request) != 1 || activeSector(request, mode) != slot)
        relinquish();
    const auto period = request(rate, 1, {});
    const auto binding = request(mapping, 3, {});
    if (period.size() != 16 || binding.size() != 16)
        throw QStringLiteral("Could not verify the original mouse settings.");
    if (period[0] != previousRate || !binding.startsWith(previousMap))
        relinquish();
    if (current == 1)
        endReports();
    diverted = 0;
    interval = 0;
    pendingButtons = -1;
    pendingInterval = 0;
    return failure;
}
} // namespace crosspoint::mouse
