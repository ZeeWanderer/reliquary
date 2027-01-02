module;
#include <QByteArray>
#include <QString>
#include <functional>
#include <optional>

module crosspoint.keycontrols;

namespace crosspoint::fnRow
{
namespace
{
State query(const KeyboardRequest &request, int index)
{
    // Current host only. The Fn lock capability describes a physical
    // shortcut, independent of the normal software setting.
    const auto result = request(index, 0, QByteArray::fromHex("ff0000"), 650);
    if (result.size() != 16 || quint8(result[1]) > 1 || quint8(result[2]) > 1)
        throw QStringLiteral("Unexpected function row response.");
    return State{quint8(result[0]), bool(result[1]), bool(result[2]), quint8(result[3])};
}

bool relevant(const QByteArray &report, int address, int feature, const State &known)
{
    // FLockChange carries the same first four fields as the current-host
    // query. Ignore command replies, other slots and unrelated host events.
    if (feature < 1 || feature >= 255 || report.size() != 20 || report[0] != 0x11 ||
        quint8(report[1]) != address || quint8(report[2]) != feature || report[3] != 0 ||
        quint8(report[5]) > 1 || quint8(report[6]) > 1)
        return false;
    const int host = quint8(report[4]);
    return host == 0xff || known.host == 0xff || known.host == host;
}
}

bool changed(const QByteArray &report, int address, int feature, const State &known)
{
    return relevant(report, address, feature, known) && bool(report[5]) != known.inverted;
}

bool invalidates(const QByteArray &report, int address, int feature, const State &known)
{
    return relevant(report, address, feature, known) &&
           (bool(report[5]) != known.inverted || bool(report[6]) != known.factory ||
            quint8(report[7]) != known.capabilities);
}

std::optional<State> readCurrent(const KeyboardRequest &request)
{
    if (const int index = keyboardFeature(request, 0x40a3))
        return query(request, index);
    return {};
}

State transfer(const KeyboardRequest &request, const KeyboardAttached &attached,
               std::optional<Change> change, const std::function<std::optional<State>()> &recheck,
               const std::function<bool()> &stillCurrent)
{
    const int index = keyboardFeature(request, 0x40a3);
    if (!index)
        throw QStringLiteral("This keyboard does not support Fn inversion.");
    const auto current = query(request, index);
    if (!attached || !attached())
        throw QStringLiteral("Keyboard reconnected. Refresh the Fn row.");
    if (!change)
        return current;
    if (current != change->previous || (stillCurrent && !stillCurrent()))
        throw QStringLiteral("The function row changed. Refresh before applying.");
    if (current.inverted == change->inverted)
        return current;

    auto expected = current;
    expected.inverted = change->inverted;
    auto data = QByteArray::fromHex("ff0000");
    data[1] = char(expected.inverted);
    bool acknowledged = false;
    try {
        // The setter acknowledges the command. Only a fresh current-host
        // read reports the setting, factory default and capabilities.
        const auto reply = request(index, 1, data, 650);
        acknowledged = reply.size() == 16;
        if (acknowledged && attached()) {
            const auto observed = query(request, index);
            if (observed == expected && attached())
                return observed;
            // A complete but different sample cannot be retried into a match.
            acknowledged = false;
        }
    } catch (const QString &) {
        // The write may have reached the keyboard. Do not resend it.
    }
    // A receiver can announce the slot between SET and GET. Only the
    // owner of the transport can prove this is still the same keyboard.
    if (acknowledged && recheck && recheck() == expected)
        return expected;
    throw QStringLiteral("Change unconfirmed. Refresh to check the keyboard.");
}
}
