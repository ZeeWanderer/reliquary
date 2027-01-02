module;
#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QVariantMap>
#include <QtEndian>
#include <algorithm>
#include <optional>
#include <stop_token>

export module crosspoint.slottransfer;
import crosspoint.effects;
import crosspoint.hidpp;
import crosspoint.zone;

// Only the simulated device target builds this module. A successful
// transfer to the simulator does not establish power-loss behavior.
namespace crosspoint::hidpp
{
export struct SlotSpeeds {
    QList<int> levels;
    int normal, shift;
};

namespace
{
void setSpeeds(QByteArray &image, const SlotSpeeds &speeds, const QList<int> &before)
{
    const auto &levels = speeds.levels;
    if (levels.size() > 5 || !levels.contains(speeds.normal) || !levels.contains(speeds.shift))
        throw QStringLiteral("Choose Default and Shift from the stored stages.");
    // A role-only change must leave any holes in the original array.
    for (int i = 0; i < 5; ++i) {
        if (i < levels.size() && (!validDpi(levels[i]) || levels.indexOf(levels[i]) != i))
            throw QStringLiteral("Each onboard DPI stage needs a distinct supported speed.");
        auto *stage = image.data() + 3 + 2 * i;
        if (before != levels)
            qToLittleEndian<quint16>(levels.value(i), stage);
        const int dpi = qFromLittleEndian<quint16>(stage);
        if (dpi == speeds.normal)
            image[1] = char(i);
        if (dpi == speeds.shift)
            image[2] = char(i);
    }
}

QByteArray firstZone(const Lighting &lights)
{
    // An onboard zone cannot represent layered software effects.
    if (lights.saving || lights.synchronized || lights.mode != "off" || !lights.painted.isEmpty() ||
        lights.sequence || lights.visual || lights.saturation < 0 || lights.saturation > 255)
        throw QStringLiteral("Use a single keyboard background.");
    if (lights.pattern == "off")
        return QByteArray(11, 0);
    if (lights.pattern == "fixed" || lights.pattern == "keyboardRipple") {
        if (lights.rest.isEmpty() || lights.rest.first().size() != 3 || lights.brightness < 1 ||
            lights.brightness > 100 || !std::ranges::all_of(lights.rest, [&](const auto &rgb) {
                return rgb == lights.rest.first();
            }))
            throw QStringLiteral("The onboard effect needs one color.");
        // The agent serializes fixed lighting with the steady selector 02.
        if (lights.pattern == "fixed")
            return QByteArray(1, 1) + lights.rest.first() + char(2) + QByteArray(6, 0);
    }
    if (lights.pattern != "wave" || !waveName(lights.direction).isEmpty()) {
        if (const auto effect = zone::effect(lights, false, true))
            return QByteArray(1, char(effect->id)) + effect->parameters;
    }
    throw QStringLiteral("This lighting effect cannot be stored on the keyboard.");
}

void checkZone(const Request &request, int id)
{
    const auto rgb = feature(request, 0x8071, 3);
    const auto zones = lightingZones(request, rgb, 1);
    if (zones.size() != 1 || zones.first().location != 1 || zones.first().effects.count(id) != 1)
        throw QStringLiteral("The keyboard did not report this effect.");
}

void sendSector(const Request &request, int profile, int sector, const QByteArray &image)
{
    // HID++ 8100 v0. No retry after BeginWrite, even if EndWrite was
    // lost. Data has no offset, so replaying a page could shift the rest.
    const auto send = [&](int function, const QByteArray &args) {
        try {
            return request(profile, function, args).size() == 16;
        } catch (const QString &) {
            return false;
        }
    };
    QByteArray begin(6, 0);
    qToBigEndian<quint16>(sector, begin.data());
    qToBigEndian<quint16>(image.size(), begin.data() + 4);
    if (!send(6, begin))
        return;
    for (int offset = 0; offset < image.size(); offset += 16) {
        if (!send(7, image.mid(offset, 16).leftJustified(16, char(0xff))))
            break;
    }
    // The agent closes a started transfer even on a failed page.
    // Neither a success reply nor silence confirms the resulting bytes.
    send(8, {});
}
}

export class SlotChange
{
public:
    enum class State { Original, Revised, Unknown };

    static SlotChange mouse(const Request &request, const QByteArray &paired, const Directory &shown,
                            int number, const std::optional<SlotSpeeds> &speeds, std::optional<int> hz)
    {
        if (shown.model != Model::G502X)
            throw QStringLiteral("Expected a mouse slot.");
        const auto slot = inspectSlot(request, paired, shown, number);
        if (!slot.selectable)
            throw QStringLiteral("Use an enabled spare slot with both primary clicks and valid DPI roles.");
        SlotChange change(paired, shown, number, slot.image);
        if (hz) {
            if (*hz != 125 && *hz != 250 && *hz != 500 && *hz != 1000)
                throw QStringLiteral("Unsupported onboard report rate.");
            change.revised[0] = char(1000 / *hz);
        }
        if (speeds)
            setSpeeds(change.revised, *speeds, slot.levels);
        change.seal();
        return change;
    }

    static SlotChange keyboard(const Request &request, const QByteArray &paired, const Directory &shown,
                               const Lighting &lights)
    {
        if (shown.model != Model::ProXTkl)
            throw QStringLiteral("Expected a keyboard slot.");
        const auto zone = firstZone(lights);
        const auto slot = inspectSlot(request, paired, shown, 1);
        if (!shown.entries.first().enabled || slot.background.isEmpty())
            throw QStringLiteral("Cannot restore the current keyboard effect.");
        SlotChange change(paired, shown, 1, slot.image);
        // Compare what the profile represents. Full brightness has two
        // encodings and several raw saturations map to one percentage.
        const auto background = slotBackground(zone);
        if (background.isEmpty())
            throw QStringLiteral("Cannot verify the proposed keyboard effect.");
        if (background != slot.background)
            change.revised.replace(208, 11, zone);
        change.seal();
        return change;
    }

    State check(const Request &request) const
    {
        try {
            const auto image = inspectSlot(request, pairing, directory, position).image;
            if (image == original)
                return State::Original;
            if (image == revised)
                return State::Revised;
        } catch (const QString &) {
            // An unreadable sector or a different unit proves neither state.
        }
        return State::Unknown;
    }

    State apply(const Request &request, std::stop_token stop = {}) const
    {
        return transfer(request, State::Original, revised, stop);
    }

    State restore(const Request &request, std::stop_token stop = {}) const
    {
        return transfer(request, State::Revised, original, stop);
    }

private:
    SlotChange(const QByteArray &paired, const Directory &shown, int number, const QByteArray &image)
        : pairing(paired), directory(shown), position(number), original(image), revised(image) {}

    void seal()
    {
        if (revised == original)
            throw QStringLiteral("The slot already contains these settings.");
        qToBigEndian<quint16>(profileChecksum(QByteArrayView(revised).first(253)), revised.data() + 253);
    }

    State transfer(const Request &request, State expected, const QByteArray &target, std::stop_token stop) const
    {
        if (stop.stop_requested())
            throw QStringLiteral("Slot transfer cancelled.");
        // Both the proposal and its exact inverse must be representable.
        if (directory.model == Model::G502X) {
            const int sensor = feature(request, 0x2201, 2);
            const auto mask = request(feature(request, 0x8060, 0), 0, {});
            const int needed = (1 << (original[0] - 1)) | (1 << (revised[0] - 1));
            if (!request(sensor, 1, {}).startsWith(QByteArray::fromHex("000064e0326400")) ||
                mask.size() != 16 || (quint8(mask[0]) & needed) != needed)
                throw QStringLiteral("Cannot confirm the sensor range and report rates.");
        } else {
            checkZone(request, quint8(original[208]));
            if (original[208] != revised[208])
                checkZone(request, quint8(revised[208]));
        }
        const int profile = feature(request, 0x8100, 0);
        if (check(request) != expected || feature(request, 0x8100, 0) != profile)
            throw QStringLiteral("The slot changed. Review the device again.");
        if (stop.stop_requested())
            throw QStringLiteral("Slot transfer cancelled.");
        // Once started, finish and re-read even if the editor goes away.
        sendSector(request, profile, directory.entries.at(position - 1).sector, target);
        return check(request);
    }

    QByteArray pairing;
    Directory directory;
    int position;
    QByteArray original, revised;
};
}
