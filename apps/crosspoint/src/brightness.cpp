module;
#include <QByteArray>
#include <QString>
#include <QtEndian>

module crosspoint.hidpp;

namespace crosspoint::hidpp
{
namespace
{
// The TKL exposes a hardware dimmer independent of the RGB effect and
// per-profile output intensity. Other 8040 layouts can require a separate
// power switch, have a nonzero floor or use a different scale.
Brightness sampleBrightness(const Request &request, int &dimmer)
{
    const int info = feature(request, 3, 4);
    const auto identity = deviceInfo(request, info, Model::ProXTkl, {});
    dimmer = feature(request, 0x8040, 0);
    if (dimmer == info)
        throw QStringLiteral("Cannot identify the keyboard dimmer.");
    const auto range = request(dimmer, 0, {});
    if (range.size() != 16 || !range.startsWith(QByteArray::fromHex("0064050300000000")))
        throw QStringLiteral("Unknown keyboard brightness range.");
    const auto data = request(dimmer, 1, {});
    if (data.size() != 16 || qFromBigEndian<quint16>(data.constData()) > 100 ||
        deviceInfo(request, info, Model::ProXTkl, {}) != identity)
        throw QStringLiteral("Cannot verify keyboard brightness. Refresh to check again.");
    return {identity, quint8(data[1])};
}
}

Brightness keyboardBrightness(const Request &request)
{
    int index;
    return sampleBrightness(request, index);
}

Brightness setKeyboardBrightness(const Request &request, const Brightness &shown, int target, const Attached &attached)
{
    if (target < 0 || target > 100 || shown.identity.isEmpty())
        throw QStringLiteral("Refresh before adjusting keyboard brightness.");
    int index;
    const auto before = sampleBrightness(request, index);
    if (before != shown || !attached || !attached())
        throw QStringLiteral("Keyboard or brightness changed. Refresh before adjusting it.");
    if (target == before.value)
        return before;
    try {
        // One absolute level, sent once. The keyboard's physical controls
        // may also move the dimmer. Always report the level read back.
        if (request(index, 2, QByteArray(1, 0) + char(target)).size() != 16)
            throw QStringLiteral("Missing acknowledgement.");
        const auto after = keyboardBrightness(request);
        if (after.identity != before.identity)
            throw QStringLiteral("Keyboard changed.");
        return after;
    } catch (const QString &) {
        throw QStringLiteral("Could not confirm the new level. Refresh to check the keyboard.");
    }
}
}
