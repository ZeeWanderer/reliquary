module;
#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <atomic>
#include <functional>
#include <optional>

module crosspoint.keycontrols;
import crosspoint.effects;

namespace crosspoint::gameMode
{
namespace
{
// Context menu, left Super, Bluetooth, brightness and LIGHTSPEED.
// The last three controls are above the main key field.
constexpr int required[] = {79, 396, 345, 388, 394};
const QMap<QString, int> &controls(KeyLayout layout = KeyLayout::US)
{
    const auto build = [](KeyLayout layout) {
        QMap<QString, int> result;
        for (const auto &key : lamps(layout))
            if (key.control)
                result.insert(QString::fromLatin1(key.name), key.control);
        return result;
    };
    static const auto us = build(KeyLayout::US);
    static const auto international = build(KeyLayout::International);
    return layout == KeyLayout::International ? international : us;
}
}

QString role(const QString &key)
{
    const int id = controls().value(key);
    if (!id || id == 52) // Keep Fn available for the physical lock chord.
        return "reserved";
    for (const int control : required)
        if (control == id)
            return "fixed";
    return "editable";
}

bool editable(const QString &key)
{
    return role(key) == "editable";
}

QSet<QString> selection(const QString &unit, const QJsonObject &base, const QJsonObject &local)
{
    QSet<QString> result;
    const auto prefix = unit + "/block:";
    for (const auto *fields : {&base, &local}) {
        for (auto it = fields->begin(); it != fields->end(); ++it) {
            if (!it.key().startsWith(prefix))
                continue;
            const auto key = it.key().sliced(prefix.size());
            if (!it.value().isBool() || !editable(key))
                throw QStringLiteral("Invalid Game Mode setting. Check the profile.");
            if (it.value().toBool())
                result.insert(key);
            else
                result.remove(key);
        }
    }
    return result;
}

namespace
{
QByteArray read(const KeyboardRequest &request, int index, int function, const QByteArray &args = {})
{
    const auto page = request(index, function, args, 650);
    if (page.size() != 16)
        throw QStringLiteral("Incomplete Game Mode report.");
    return page;
}

State indicators(quint8 flags)
{
    return {bool(flags & 1), bool(flags & 2), {}};
}

State switchState(const KeyboardRequest &request, int mode)
{
    return indicators(quint8(read(request, mode, 1)[0]));
}
}

std::optional<State> switchEvent(const QByteArray &packet, int address, int feature)
{
    // Feature 4523 event zero carries the two indicators in the first
    // byte. Command replies have a nonzero software ID.
    if (!((packet.size() == 7 && packet[0] == 0x10) || (packet.size() == 20 && packet[0] == 0x11)) ||
        (address != 0xff && (address < 1 || address > 6)) || quint8(packet[1]) != address ||
        feature <= 0 || feature >= 255 || quint8(packet[2]) != feature || packet[3] != 0)
        return {};
    return indicators(quint8(packet[4]));
}

std::optional<State> readSwitch(const KeyboardRequest &request)
{
    if (const int mode = keyboardFeature(request, 0x4523))
        return switchState(request, mode);
    return {};
}

Transfer::Completion Transfer::completion(bool cancelled, bool sameGrant, bool sameAttachment) const
{
    if (!sameGrant)
        return Completion::Ignore;
    // A foreground change can supersede the sample but cannot undo a
    // dispatched write. A lost acknowledgement still requires Retry.
    if (write == Unconfirmed)
        return Completion::Report;
    // An acknowledgement from before sleep describes the old keyboard
    // state. It cannot suppress a replacement on the current attachment.
    if (!sameAttachment)
        return Completion::Ignore;
    if (!cancelled)
        return Completion::Report;
    return write == Acknowledged ? Completion::Remember : Completion::Ignore;
}

Transfer::Recovery Transfer::recovery(bool detached, bool retrying) const
{
    // Only a known attachment loss can trigger a fresh sync. A write
    // without an acknowledgement keeps its explicit Retry requirement.
    if (write == Unconfirmed || !detached)
        return Recovery::Pause;
    return retrying ? Recovery::WaitForDevice : Recovery::Recheck;
}

State Transfer::run(const KeyboardRequest &exchange, const std::atomic_bool &cancelled,
                    const KeyboardAttached &attached, const std::optional<QSet<QString>> &keys, KeyLayout layout,
                    const std::function<void(int)> &observe)
{
    write = Unsent;
    const auto check = [&] {
        if (cancelled)
            throw QStringLiteral("Cancelled");
    };
    const KeyboardRequest request = [&](int index, int fn, const QByteArray &data, int timeout) {
        check();
        return exchange(index, fn, data, timeout);
    };
    const int mode = keyboardFeature(request, 0x4523), list = keyboardFeature(request, 0x1b10);
    if (!mode || !list)
        throw QStringLiteral("Unsupported Game Mode firmware.");
    if (mode == list || quint8(read(request, list, 0)[0]) != 128)
        throw QStringLiteral("Unexpected Game Mode control list.");
    QMap<int, int> positions;
    for (int start = 0; start < 128; start += 8) {
        const auto page = read(request, list, 1, QByteArray(1, char(start)));
        for (int i = 0; i < 8; ++i) {
            const int id = (quint8(page[i * 2]) << 8) | quint8(page[i * 2 + 1]);
            if (id)
                positions.insert(id, positions.contains(id) ? -1 : start + i);
        }
    }
    QByteArray mask(16, 0);
    const auto block = [&](int id) {
        const int bit = positions.value(id, -1);
        if (bit < 0)
            throw QStringLiteral("A required Game Mode key is missing or ambiguous.");
        mask[bit / 8] |= char(1 << (bit % 8));
    };
    for (const int id : required)
        block(id);
    if (!keys && observe) {
        check();
        observe(mode);
    }
    auto result = switchState(request, mode);
    const auto &ids = controls(layout);
    for (auto it = ids.cbegin(); it != ids.cend(); ++it)
        if (editable(it.key()) && positions.value(it.value(), -1) < 0)
            result.unavailable.append(it.key());
    if (keys) {
        for (const auto &name : *keys) {
            if (!editable(name) || result.unavailable.contains(name))
                throw QStringLiteral("Unavailable Game Mode key: %1. Clear its block first.").arg(name);
            block(ids.value(name));
        }
    }
    const auto verify = [&] {
        if (!attached || !attached())
            throw QStringLiteral("Keyboard reconnected. Check Game Mode again.");
    };
    verify();
    if (!keys)
        return result;
    // 0x4523 fn 0 always replaces the full list, even with no payload.
    // There is no getter for this list. Never retry an ambiguous write.
    check();
    write = Unconfirmed;
    try {
        if (exchange(mode, 0, mask, 2200).size() != 16)
            throw QStringLiteral("Incomplete reply.");
        write = Acknowledged;
    } catch (const QString &) {
        throw QStringLiteral("Game Mode update unconfirmed. Check the keyboard before retrying.");
    }
    verify();
    return result;
}
}
