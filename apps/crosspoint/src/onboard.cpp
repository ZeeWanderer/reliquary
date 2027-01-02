module;
#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QtEndian>
#include <bit>
#include <functional>

module crosspoint.hidpp;
import crosspoint.effects;

namespace crosspoint::hidpp
{
namespace
{
// G502 X format 03 and PRO X TKL format 05. Sector zero contains the
// directory. Never follow a reference beyond the model's profile area.
QByteArray readSector(const Request &request, Model model, int profile, int sector)
{
    if (sector < 1 || sector > format(model).profiles)
        throw QStringLiteral("Invalid onboard slot.");
    QByteArray args(4, 0), data;
    args[1] = char(sector);
    data.reserve(255);
    for (int offset = 0; offset < 240; offset += 16) {
        args[3] = char(offset);
        const auto page = request(profile, 5, args);
        if (page.size() != 16)
            throw QStringLiteral("Incomplete onboard profile. Try again.");
        data += page;
    }
    // The last full report overlaps the previous report by one byte.
    args[3] = char(239);
    const auto tail = request(profile, 5, args);
    if (tail.size() != 16 || tail.front() != data.back())
        throw QStringLiteral("Onboard profile changed while reading. Try again.");
    data += tail.sliced(1);
    return data;
}

QString label(const char *words)
{
    QString result;
    for (int i = 0; i < 24; ++i) {
        const auto unit = qFromLittleEndian<quint16>(words + 2 * i);
        if (!unit || unit == 0xffff)
            break;
        const QChar c(unit);
        if (c.category() != QChar::Other_Control && c.category() != QChar::Other_Format)
            result += c;
    }
    return result.isValidUtf16() ? result.simplified() : QString{};
}

constexpr const char *modifiers[] = {"Ctrl", "Shift", "Alt", "Meta", "R Ctrl", "R Shift", "R Alt", "R Meta"};

QString keyLabel(int usage)
{
    if (usage >= 4 && usage <= 29)
        return QString(QChar('A' + usage - 4));
    if (usage >= 30 && usage <= 39)
        return QString::number((usage - 29) % 10);
    if (usage >= 58 && usage <= 69)
        return QStringLiteral("F%1").arg(usage - 57);
    if (usage >= 104 && usage <= 115)
        return QStringLiteral("F%1").arg(usage - 91);
    static constexpr const char *names[] = {
        "Enter", "Esc", "Backspace", "Tab", "Space", "-", "=", "[", "]", "\\", "#", ";",
        "'", "`", ",", ".", "/", "Caps Lock"
    };
    if (usage >= 40 && usage <= 57)
        return QString::fromLatin1(names[usage - 40]);
    static constexpr const char *navigation[] = {
        "Print Screen", "Scroll Lock", "Pause", "Insert", "Home", "Page Up", "Delete",
        "End", "Page Down", "Right", "Left", "Down", "Up", "Num Lock", "Num /",
        "Num *", "Num -", "Num +", "Num Enter"
    };
    if (usage >= 70 && usage <= 88)
        return QString::fromLatin1(navigation[usage - 70]);
    if (usage >= 89 && usage <= 98)
        return QStringLiteral("Num %1").arg((usage - 88) % 10);
    if (usage == 99)
        return QStringLiteral("Num .");
    if (usage == 101)
        return QStringLiteral("Menu");
    if (usage >= 224 && usage <= 231)
        return QString::fromLatin1(modifiers[usage - 224]);
    return QStringLiteral("Key 0x%1").arg(usage, 2, 16, QChar('0'));
}

QString chord(int arg)
{
    QStringList parts;
    for (int i = 0; i < 8; ++i)
        if (arg & (0x100 << i))
            parts.append(QString::fromLatin1(modifiers[i]));
    if (arg & 255)
        parts.append(keyLabel(arg & 255));
    return parts.join('+');
}

QString binding(Model model, int code, int arg)
{
    if (code == 0x8000 || code == 0x9000)
        return QStringLiteral("Unassigned");
    // A reference is not proof of a sequence. Never read its target.
    if (arg < 255 && code > format(model).profiles && code < format(model).sectors)
        return QStringLiteral("Macro reference");
    if (code == 0x8001 && std::has_single_bit(unsigned(arg))) {
        static constexpr const char *names[] = {"Left click", "Right click", "Middle click", "Back", "Forward"};
        const int index = std::countr_zero(unsigned(arg));
        return index < 5 ? QString::fromLatin1(names[index]) : QStringLiteral("Mouse %1").arg(index + 1);
    }
    if (code == 0x8002 && arg)
        return chord(arg);
    if (code == 0x8003) {
        switch (arg) {
        case 0xb5: return QStringLiteral("Next track");
        case 0xb6: return QStringLiteral("Previous track");
        case 0xb7: return QStringLiteral("Stop");
        case 0xcd: return QStringLiteral("Play / pause");
        case 0xe2: return QStringLiteral("Mute");
        case 0xe9: return QStringLiteral("Volume up");
        case 0xea: return QStringLiteral("Volume down");
        }
    }
    switch (code) {
    case 0x9001: return QStringLiteral("Scroll left");
    case 0x9002: return QStringLiteral("Scroll right");
    case 0x9003: return QStringLiteral("DPI up");
    case 0x9004: return QStringLiteral("DPI down");
    case 0x9005: return QStringLiteral("Cycle DPI");
    case 0x9006: return QStringLiteral("Default DPI");
    case 0x9007: return QStringLiteral("DPI Shift");
    case 0x9008: return QStringLiteral("Next profile");
    case 0x9009: return QStringLiteral("Previous profile");
    case 0x900a: return QStringLiteral("Cycle onboard slots");
    case 0x900b: return QStringLiteral("G-Shift");
    case 0x900c: return QStringLiteral("Battery level");
    case 0x900d: return QStringLiteral("Activate profile");
    case 0x9010: return QStringLiteral("Scroll down");
    case 0x9011: return QStringLiteral("Scroll up");
    case 0x901c: return QStringLiteral("Toggle wheel mode");
    case 0x901d: return QStringLiteral("Cycle ratchet force");
    default: return QStringLiteral("Unknown");
    }
}

QString storedLighting(const char *entry)
{
    // One verified 8071 zone. Never infer the current effect from flash
    // or substitute the second zone when the first one is empty.
    switch (quint8(entry[0])) {
    case 0x00: return QStringLiteral("Off");
    case 0x01: return QStringLiteral("Fixed #") + QString::fromLatin1(QByteArray(entry + 1, 3).toHex().toUpper());
    case 0x0a: return QStringLiteral("Breathing");
    case 0x15: return QStringLiteral("Cycle");
    case 0x16: return QStringLiteral("Color wave");
    case 0x17: return QStringLiteral("Ripple");
    case 0xff: return {};
    default: return QStringLiteral("Unknown");
    }
}

QStringList bindings(Model model, const char *bank, const char *primary = nullptr)
{
    QStringList result;
    // The G502 X factory productivity profile leaves the G-Shift
    // selector's own shifted position empty. Later positions are live.
    // Elsewhere FF still ends the bank. Never follow it into padding.
    const int count = format(model).buttons;
    for (int i = 0; i < count; ++i) {
        const int code = qFromBigEndian<quint16>(bank + 4 * i);
        const int arg = qFromBigEndian<quint16>(bank + 4 * i + 2);
        if (code == 0xffff && arg == 0xffff) {
            if (primary && model == Model::G502X && qFromBigEndian<quint32>(primary + 4 * i) == 0x900b0000) {
                result.append(QString{});
                continue;
            }
            break;
        }
        result.append(binding(model, code, arg));
    }
    return result;
}
}

quint16 profileChecksum(QByteArrayView data)
{
    quint16 crc = 0xffff;
    for (const auto byte : data) {
        crc ^= quint16(quint8(byte)) << 8;
        for (int bit = 0; bit < 8; ++bit)
            crc = quint16((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
    }
    return crc;
}

// Decode only fields the software effect can reproduce. The stored
// intensity uses zero for full scale, unlike the profile's mute value.
QVariantMap slotBackground(QByteArrayView zone)
{
    if (zone.size() != 11)
        return {};
    const auto *entry = zone.data();
    const auto id = quint8(entry[0]);
    const auto color = [&] { return "#" + QString::fromLatin1(QByteArray(entry + 1, 3).toHex()); };
    const auto saturation = [](quint8 value) { return (value * 100 + 127) / 255; };
    if (id == 0)
        return {{"pattern", "off"}};
    if (id == 1)
        return {{"pattern", "fixed"}, {"baseColor", color()}};
    const int period = qFromBigEndian<quint16>(entry + (id == 0x0a ? 4 : 7));
    if (id == 0x17) {
        if (!rippleStep.contains(period))
            return {};
        return {{"pattern", "keyboardRipple"}, {"rippleColor", color()},
                {"ripplePeriod", period}, {"saturation", saturation(entry[4])}};
    }
    const int intensity = quint8(entry[id == 0x0a ? 7 : 9]);
    if (intensity > 100 || !cyclePeriod.contains(period))
        return {};
    const int brightness = intensity ? intensity : 100;
    if (id == 0x0a)
        return {{"pattern", "breathe"}, {"baseColor", color()}, {"period", period}, {"brightness", brightness}};
    QVariantMap fields{{"period", period}, {"brightness", brightness}, {"saturation", saturation(entry[2])}};
    if (id == 0x16) {
        const auto direction = waveName(WaveDirection(quint8(entry[10])));
        if (direction.isEmpty())
            return {};
        fields.insert("pattern", "wave");
        fields.insert("waveDirection", direction);
    } else if (id == 0x15) {
        fields.insert("pattern", "cycle");
        fields.insert("reverse", false);
    } else {
        return {};
    }
    return fields;
}

SlotDetails readProfile(const Request &request, Model model, int profile, int sector)
{
    const auto bytes = readSector(request, model, profile, sector);
    const auto *data = bytes.constData();
    if (profileChecksum(QByteArrayView(data, 253)) != qFromBigEndian<quint16>(data + 253))
        throw QStringLiteral("Onboard profile checksum failed. Try reading the slot again.");

    SlotDetails result;
    result.image = bytes;
    result.name = label(data + 160);
    result.buttons = bindings(model, data + 32);
    result.shifted = bindings(model, data + 96, data + 32);
    if (model == Model::ProXTkl) {
        result.lighting = storedLighting(data + 208);
        result.background = slotBackground(QByteArrayView(data + 208, 11));
        return result;
    }

    const auto interval = quint8(data[0]);
    const auto normal = quint8(data[1]), shift = quint8(data[2]);
    if ((interval != 1 && interval != 2 && interval != 4 && interval != 8) || normal >= 5 || shift >= 5)
        throw QStringLiteral("Unrecognized onboard report rate or DPI selection.");
    result.hz = 1000 / interval;
    // Roles index physical positions. Removing zero placeholders or
    // sorting speeds before resolving them changes the meaning of a slot.
    for (int i = 0; i < 5; ++i) {
        const int dpi = qFromLittleEndian<quint16>(data + 3 + 2 * i);
        if (!dpi)
            continue;
        if (!validDpi(dpi))
            throw QStringLiteral("Unrecognized onboard DPI stage.");
        result.levels.append(dpi);
        if (i == normal)
            result.normal = dpi;
        if (i == shift)
            result.shift = dpi;
    }
    const auto first = qFromBigEndian<quint32>(data + 32);
    if (first == 0x80010001 || first == 0x80010002)
        result.primary = int(first & 3);
    // Require both ordinary clicks on the main layer, including a
    // left-handed layout. Never infer a usable click from a macro.
    const auto second = qFromBigEndian<quint32>(data + 36);
    if (result.normal && result.shift && result.primary && second == (first ^ 3u))
        result.selectable = true;
    return result;
}
}
