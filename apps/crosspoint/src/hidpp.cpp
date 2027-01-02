module;
#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <optional>
#include <utility>

module crosspoint.hidpp;
import crosspoint.firmware;
import crosspoint.keycontrols;

namespace crosspoint::hidpp
{
bool validDpi(int value)
{
    return value >= 100 && value <= 25600 && value % 50 == 0;
}

bool validProfileSector(QByteArrayView slot, Model model)
{
    return slot.size() == 2 && !slot[0] && slot[1] && quint8(slot[1]) <= format(model).profiles;
}

int readDpi(const Request &request, int sensor)
{
    const auto result = request(sensor, 2, {});
    if (result.size() != 16)
        throw QStringLiteral("Incomplete sensor reading.");
    const int pos = result[1] || result[2] ? 1 : 3;
    const int value = quint8(result[pos]) * 256 + quint8(result[pos + 1]);
    if (result[0] || !validDpi(value))
        throw QStringLiteral("Cannot read the original sensor speed.");
    return value;
}

namespace
{
void readDirectory(const Request &request, int profile, const QByteArray &active, Reading &result)
{
    // Feature 8100 v0. One four-byte record per slot and a terminator.
    // Only read the directory in sector zero. Factory defaults cannot
    // establish what is enabled in the current user directory.
    const int count = result.capacity;
    QByteArray args(4, 0);
    auto entries = request(profile, 5, args);
    if (entries.size() != 16)
        return;
    if (count > 3) {
        args[3] = 16;
        const auto page = request(profile, 5, args);
        if (page.size() != 16)
            return;
        entries += page;
    }
    const QByteArray end(2, char(0xff));
    if (entries.mid(count * 4, 2) != end)
        return;
    QList<Slot> rows;
    int seen = 0, slot = 0;
    for (int i = 0; i < count; ++i) {
        const auto id = entries.mid(i * 4, 2);
        if (id == end)
            break;
        const int sector = quint8(id[1]);
        if (!validProfileSector(id, result.directory.model) || (seen & (1 << sector)))
            return;
        seen |= 1 << sector;
        rows.append(Slot{sector, entries[i * 4 + 2] != 0});
        if (id == active && rows.last().enabled)
            slot = i + 1;
    }
    result.directory.entries = rows;
    result.activeSlot = slot;
}
int profileCount(Model model, const QByteArray &layout)
{
    if (model == Model::G502X && layout.startsWith(QByteArray::fromHex("01030105020b1000ff")))
        return format(model).profiles;
    // Byte 9 also determines the number of keyboard assignments. Match
    // the twelve-position layout before interpreting the two banks.
    if (model == Model::ProXTkl && layout.startsWith(QByteArray::fromHex("01050101010c0600ff0a")))
        return format(model).profiles;
    return 0;
}
} // namespace

QByteArray lightingHeader(const Request &request, int rgb, int maxZones)
{
    const auto header = request(rgb, 0, QByteArray::fromHex("ffff00"));
    if (header.size() != 16 || !header.startsWith(QByteArray::fromHex("ff00")))
        return {};
    const int count = quint8(header[2]);
    // Bound the work on a shared HID worker. Treat a truncated inventory as
    // unavailable so it cannot hide an effect or change a slot number.
    if (!count || count > maxZones)
        return {};
    return header;
}

std::optional<QList<int>> wholeKeyboardEffects(const Request &request, int rgb, int count)
{
    // The virtual zone has its own slot count. A partial list must never
    // authorize further reads of custom lighting metadata.
    if (count > 16)
        return {};
    QList<int> result;
    auto query = QByteArray::fromHex("ff000000");
    for (int i = 0; i < count; ++i) {
        query[1] = char(i);
        const auto row = request(rgb, 0, query);
        if (row.size() != 16 || row[0] != query[0] || row[1] != query[1])
            return {};
        result.append(quint8(row[2]) * 256 + quint8(row[3]));
    }
    return result;
}

static QList<LightingZone> readZones(const Request &request, int rgb, int count)
{
    int remaining = 32;
    QList<LightingZone> result;
    for (int z = 0; z < count; ++z) {
        QByteArray query(3, 0);
        query[0] = char(z);
        query[1] = char(0xff);
        const auto info = request(rgb, 0, query);
        if (info.size() != 16 || quint8(info[0]) != z || info[1])
            return {};
        const int effects = quint8(info[4]);
        if (!effects || effects > 16 || effects > remaining)
            return {};
        remaining -= effects;
        LightingZone zone{quint8(info[2]) * 256 + quint8(info[3]), {}};
        for (int slot = 0; slot < effects; ++slot) {
            query[1] = char(slot);
            const auto row = request(rgb, 0, query);
            if (row.size() != 16 || quint8(row[0]) != z || quint8(row[1]) != slot)
                return {};
            zone.effects.append(quint8(row[2]) * 256 + quint8(row[3]));
        }
        result.append(std::move(zone));
    }
    return result;
}

QList<LightingZone> lightingZones(const Request &request, int rgb, int maxZones)
{
    // Live rendering needs only the ordinary zone table.
    const auto header = lightingHeader(request, rgb, maxZones);
    return header.isEmpty() ? QList<LightingZone>{} : readZones(request, rgb, quint8(header[2]));
}

Reading inspect(const Request &request, Model model, const QByteArray &paired, bool needBattery)
{
    Reading result;
    const int info = feature(request, 0x0003, 4);
    const auto identity = deviceInfo(request, info, model, paired);
    // The sheet is observational. Rejecting one feature must not erase
    // unrelated readings. Identity and any observed mode/sector still
    // have to match at the end, outside these optional reads.
    try {
        result.firmware = firmware::application(quint8(identity[0]), [&](int entity) {
            return request(info, 1, QByteArray(1, char(entity)));
        });
    } catch (const QString &) {
        // An entity query may be unavailable even with a valid unit ID.
    }
    int profile = 0;
    result.directory.model = model;
    const auto readMode = [&] {
        const auto data = request(profile, 2, {});
        return data.size() == 16 && (data[0] == 1 || data[0] == 2) ? int(data[0]) : 0;
    };
    const auto readActive = [&] {
        const auto data = request(profile, 4, {});
        return data.size() == 16 ? data.left(2) : QByteArray{};
    };
    try {
        profile = feature(request, 0x8100, 0);
        result.mode = readMode();
        const auto layout = request(profile, 0, {});
        if (layout.size() == 16)
            result.capacity = profileCount(model, layout);
        if (result.mode == 1 && result.capacity) {
            result.directory.active = readActive();
            if (validProfileSector(result.directory.active, model)) {
                readDirectory(request, profile, result.directory.active, result);
                result.directory.identity = identity;
            }
        } else if (result.mode == 2 && model == Model::G502X && result.capacity) {
            // No slot controls the sensor in software mode.
            readDirectory(request, profile, {}, result);
        }
    } catch (const QString &) {
        // Keep the observed mode even if the directory is inaccessible.
    }
    if (model == Model::G502X) {
        try {
            result.dpi = readDpi(request, feature(request, 0x2201, 2));
        } catch (const QString &) {
            // Do not substitute the default DPI from the edited profile.
        }
    } else {
        // The lighting shortcuts are also readable in software mode,
        // where there may be no active profile sector.
        result.directory.identity = identity;
        try {
            const auto rgb = feature(request, 0x8071, 3);
            const auto header = lightingHeader(request, rgb, 8);
            if (!header.isEmpty()) {
                try {
                    result.zones = readZones(request, rgb, quint8(header[2]));
                } catch (const QString &) {
                    // The independent whole-keyboard table may still be readable.
                }
                result.wholeEffects = wholeKeyboardEffects(request, rgb, quint8(header[7]));
            }
        } catch (const QString &) {
            // Device inspection never claims the LEDs or falls back to the
            // other transport's effect list.
        }
        try {
            result.brightness = keyboardBrightness(request);
            if (result.brightness->identity != identity)
                result.brightness.reset();
        } catch (const QString &) {
            // A missing optional dimmer must not hide the Fn row or slot.
        }
        const KeyboardRequest read = [&](int i, int fn, const QByteArray &args, int) {
            return request(i, fn, args);
        };
        try {
            if (const auto row = fnRow::readCurrent(read))
                result.inverted = row->inverted;
        } catch (const QString &) {
            // Unknown inversion says nothing about the Game Mode switch.
        }
        try {
            if (const auto state = gameMode::readSwitch(read)) {
                result.gameMode = state->active;
                result.locked = state->locked;
            }
        } catch (const QString &) {
            // The switch and its lock come from the same report.
        }
    }
    try {
        const auto rate = request(feature(request, 0x8060, 0), 1, {});
        const auto interval = rate.size() == 16 ? quint8(rate[0]) : 0;
        if (interval == 1 || interval == 2 || interval == 4 || interval == 8)
            result.hz = 1000 / interval;
    } catch (const QString &) {
        // Report rate is independent of onboard profile support.
    }
    if (needBattery) {
        try {
            result.battery = unifiedBattery(request).value("battery").toString();
        } catch (const QString &) {
            // A missing reading must not block the other settings.
        }
    }
    if ((result.mode && readMode() != result.mode) ||
        (!result.directory.active.isEmpty() && readActive() != result.directory.active) ||
        deviceInfo(request, info, model, paired) != identity)
        throw QStringLiteral("Device settings changed during the check. Refresh to read again.");
    return result;
}

namespace
{
SlotDetails checkedSlot(const Request &request, const QByteArray &paired, const Directory &shown, int number,
                        int profile)
{
    const int count = format(shown.model).profiles;
    if (shown.identity.isEmpty() || !validProfileSector(shown.active, shown.model) || number < 1 ||
        number > shown.entries.size() || shown.entries.size() > count)
        throw QStringLiteral("Refresh the device in onboard mode to view this slot.");
    const int info = feature(request, 0x0003, 4);
    const auto changed = QStringLiteral("Device or profile changed. Refresh to check the active slot.");
    const auto verifyDevice = [&] {
        if (deviceInfo(request, info, shown.model, paired) != shown.identity ||
            profileCount(shown.model, request(profile, 0, {})) != count ||
            !request(profile, 2, {}).startsWith(char(1)) ||
            request(profile, 4, {}).left(2) != shown.active)
            throw changed;
    };
    const auto verifyDirectory = [&] {
        Reading check;
        check.capacity = count;
        check.directory.model = shown.model;
        readDirectory(request, profile, shown.active, check);
        if (check.directory.entries != shown.entries)
            throw changed;
    };
    // A hardware profile change can arrive during the directory read
    // itself. Include both directory reads in the device checks.
    verifyDevice();
    verifyDirectory();
    auto summary = readProfile(request, shown.model, profile, shown.entries.at(number - 1).sector);
    verifyDirectory();
    verifyDevice();
    const auto &target = shown.entries.at(number - 1);
    const int active = quint8(shown.active[1]);
    if (!target.enabled || target.sector == active || !shown.entries.contains(Slot{active, true}))
        summary.selectable = false;
    return summary;
}
}

SlotDetails inspectSlot(const Request &request, const QByteArray &paired, const Directory &shown, int number)
{
    return checkedSlot(request, paired, shown, number, feature(request, 0x8100, 0));
}

Reading activateSlot(const Request &request, const QByteArray &paired, const Directory &shown,
                     int number, const QByteArray &reviewed, const Attached &attached)
{
    if (shown.model != Model::G502X || reviewed.isEmpty())
        throw QStringLiteral("Review the mouse slot before switching.");
    const int profile = feature(request, 0x8100, 0);
    if (checkedSlot(request, paired, shown, number, profile).selectableImage() != reviewed ||
        feature(request, 0x8100, 0) != profile || !request(profile, 2, {}).startsWith(char(1)) ||
        request(profile, 4, {}).left(2) != shown.active || !attached || !attached())
        throw QStringLiteral("Onboard slot changed or unavailable. Refresh and review the buttons again.");
    const auto &target = shown.entries.at(number - 1);
    const QByteArray sector = QByteArray(1, 0) + char(target.sector);
    // The switch may succeed even when its acknowledgement is lost.
    // Never replay it. Verify the newly active directory and resample
    // DPI and rate rather than copying the proposed values.
    try {
        request(profile, 3, sector);
    } catch (const QString &) {
    }
    const auto result = inspect(request, Model::G502X, paired);
    if (result.mode != 1 || result.activeSlot != number || result.directory.active != sector ||
        result.directory.identity != shown.identity || result.directory.entries != shown.entries)
        throw QStringLiteral("Could not confirm the active mouse slot. Refresh before trying again.");
    return result;
}
}
