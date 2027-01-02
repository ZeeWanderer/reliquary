module;
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

module crosspoint.hidpp;

namespace crosspoint::hidpp
{
namespace
{
QString customName(const Request &request, int rgb, int slot)
{
    // The second byte is fixed even when Custom is not the first effect.
    // The device returns seven pages. The software ID in pages 2–3 is
    // private metadata. Only the last three pages contain the name.
    const auto fixed = QByteArray::fromHex("ff00010000");
    auto query = fixed;
    query[3] = char(slot);
    std::optional<bool> echoes;
    QByteArray name;
    for (int page = 0; page < 7; ++page) {
        query[4] = char(page);
        const auto row = request(rgb, 0, query);
        if (row.size() != 16 || (!page && row[5] != 1))
            return {};
        // C352 can return FF 00 01 00 00 for every page. HID++ matches
        // the request by software ID. If selectors are echoed instead,
        // require them in order throughout this name. Slot 0, page 0
        // cannot distinguish the two forms.
        const bool matches = row.startsWith(query);
        if (!matches && !row.startsWith(fixed))
            return {};
        if (slot || page) {
            if (echoes && *echoes != matches)
                return {};
            echoes = matches;
        }
        if (page >= 4)
            name.append(row.constData() + 5, 11);
    }
    name.truncate(32);
    if (const auto nul = name.indexOf('\0'); nul >= 0)
        name.truncate(nul);
    if (!name.isValidUtf8())
        return {};
    const auto text = QString::fromUtf8(name);
    for (const auto c : text.toUcs4())
        if (!QChar::isPrint(c) || QChar::category(c) == QChar::Separator_Line ||
            QChar::category(c) == QChar::Separator_Paragraph)
            return {};
    return text.trimmed();
}
}

StoredLighting storedLighting(const Request &request, const QByteArray &paired, const Directory &shown)
{
    const auto changed = QStringLiteral("Keyboard changed. Go back and refresh.");
    if (shown.model != Model::ProXTkl || shown.identity.isEmpty())
        throw changed;
    const int info = feature(request, 0x0003, 4);
    if (deviceInfo(request, info, shown.model, paired) != shown.identity)
        throw changed;
    const int rgb = feature(request, 0x8071, 3);
    if (rgb == info)
        throw changed;
    const auto header = lightingHeader(request, rgb, 8);
    if (header.isEmpty())
        throw QStringLiteral("Cannot read keyboard lighting. Go back and refresh.");

    StoredLighting result;
    if (header[4] & 0x20) {
        try {
            const auto get = QByteArray::fromHex("000020");
            const auto fade = request(rgb, 3, get);
            if (fade.size() == 16 && fade.startsWith(get) && (fade[3] == 1 || fade[3] == 2))
                result.sleepFade = fade[3] == 1 && fade[4] != 0;
        } catch (const QString &) {
            // The sleep transition is independent of the stored effects.
        }
    }
    try {
        if (const auto effects = wholeKeyboardEffects(request, rgb, quint8(header[7])))
            result.specialEffects = *effects;
    } catch (const QString &) {
        // An incomplete list cannot authorize a metadata query.
    }
    if (result.specialEffects.count(0x000c) == 1) {
        // Two custom shortcuts on this TKL. The number of special effects
        // is not a slot count and has no bearing on the number of reads.
        for (int slot = 0; slot < 2; ++slot) {
            try {
                result.customNames.append(customName(request, rgb, slot));
            } catch (const QString &) {
                result.customNames.append(QString{});
            }
        }
    }
    if (feature(request, 0x8071, 3) != rgb || lightingHeader(request, rgb, 8) != header ||
        deviceInfo(request, info, shown.model, paired) != shown.identity)
        throw changed;
    return result;
}
}
