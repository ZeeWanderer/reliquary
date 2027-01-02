module;
#include <QByteArray>
#include <QEasingCurve>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <array>
#include <numeric>
#include <optional>
#include <random>
#include <utility>

module crosspoint.effects;

namespace crosspoint
{
namespace
{
QByteArray scaled(const QString &hex, int brightness)
{
    if (hex.size() != 7 || hex.front() != '#')
        return {};
    const auto text = hex.mid(1).toLatin1();
    auto rgb = QByteArray::fromHex(text);
    if (rgb.toHex() != text)
        return {};
    for (char &channel : rgb)
        channel = char((quint8(channel) * brightness + 50) / 100);
    return rgb;
}
}

std::optional<Keyframes> Keyframes::parse(const QJsonObject &source, int brightness, int first)
{
    static const QMap<QString, QEasingCurve::Type> curves{
        {"linear", QEasingCurve::Linear}, {"inOutQuad", QEasingCurve::InOutQuad},
        {"outInQuad", QEasingCurve::OutInQuad}, {"inOutCubic", QEasingCurve::InOutCubic},
        {"outCirc", QEasingCurve::OutCirc}, {"inCirc", QEasingCurve::InCirc},
        {"outInCubic", QEasingCurve::OutInCubic}, {"inOutCirc", QEasingCurve::InOutCirc},
        {"outInBack", QEasingCurve::OutInBack}, {"hold", QEasingCurve::Linear}};
    static const QStringList directions{"cycle", "reverse", "bounce", "random"};
    const auto speed = source["speed"].toInt();
    const auto direction = source["direction"].toString();
    const auto items = source["frames"].toArray();
    if (brightness < 0 || brightness > 100 || source.size() != 4 || source["type"] != "animation" ||
        speed < 50 || speed > 1000 || speed % 10 || !directions.contains(direction) ||
        items.size() < 2 || items.size() > 256 || first < 0 || first >= items.size())
        return std::nullopt;

    static const auto offsets = [] {
        QMap<QString, int> result;
        int offset = 0;
        for (const auto &key : lamps()) {
            result.insert(QString::fromLatin1(key.name), offset);
            offset += 3;
        }
        return result;
    }();
    Keyframes result;
    result.frames.reserve(items.size());
    for (const auto &value : items) {
        const auto item = value.toObject();
        const auto ticks = item["length"].toInt();
        const auto fill = scaled(item["color"].toString(), brightness);
        const auto name = item["curve"].toString();
        if (item.size() != 4 || !item["keys"].isObject() || fill.isEmpty() ||
            !curves.contains(name) || ticks < 1 || ticks > 1000)
            return std::nullopt;
        auto colors = fill.repeated(lamps().size());
        const auto keys = item["keys"].toObject();
        for (auto it = keys.begin(); it != keys.end(); ++it) {
            const auto rgb = scaled(it.value().toString(), brightness);
            const int index = offsets.value(it.key(), -1);
            if (index < 0 || rgb.isEmpty())
                return std::nullopt;
            colors.replace(index, 3, rgb);
        }
        result.frames.append(Step{colors, QEasingCurve(curves.value(name)), ticks * speed, name == "hold"});
    }

    const int count = int(items.size());
    QList<int> order;
    if (direction == "random" && count > 2) {
        // Like the device agent, draw any other index, including one
        // played two steps ago. A bounded, seeded schedule lets preview
        // and output seek directly without replaying missed samples.
        std::minstd_rand random(701);
        order.reserve(count * 16);
        order.append(first);
        while (order.size() < count * 16) {
            const int next = (order.last() + 1 + int(random() % (count - 1))) % count;
            if (order.size() + 1 != count * 16 || next != first)
                order.append(next);
        }
    } else {
        order.resize(count);
        std::iota(order.begin(), order.end(), 0);
        if (direction == "reverse")
            std::reverse(order.begin() + 1, order.end());
        if (direction == "bounce")
            for (int i = count - 2; i > 0; --i)
                order.append(i);
        auto begin = order.begin();
        std::rotate(begin, std::find(begin, order.end(), first), order.end());
    }
    qint64 end = 0;
    result.timeline.reserve(order.size());
    for (int index : std::as_const(order)) {
        end += result.frames.at(index).duration;
        result.timeline.append(Segment{index, end});
    }
    return result;
}

bool Keyframes::applyPaint(const Frame &rest, const QSet<int> &masked)
{
    // Fold permanent paint into the compiled steps. A transition hidden
    // by paint can now sleep even if a later frame does visibly change.
    if (!masked.isEmpty()) {
        int offset = 0;
        for (const auto &key : lamps()) {
            if (masked.contains(key.zone)) {
                const auto color = rest.value(key.zone);
                if (color.size() != 3)
                    throw QStringLiteral("Invalid fixed key color.");
                for (auto &step : frames)
                    step.colors.replace(offset, 3, color);
            }
            offset += 3;
        }
    }
    return std::ranges::any_of(frames, [&](const Step &step) { return step.colors != frames.first().colors; });
}

Keyframes::Position Keyframes::locate(qint64 elapsed) const
{
    const auto time = std::max<qint64>(0, elapsed) % timeline.last().end;
    const auto it = std::upper_bound(timeline.begin(), timeline.end(), time,
                                     [](qint64 t, const Segment &s) { return t < s.end; });
    const auto next = it + 1 == timeline.end() ? timeline.begin() : it + 1;
    return {it->index, next->index, int(it->end - time)};
}

int Keyframes::delay(qint64 elapsed) const
{
    if (timeline.isEmpty())
        return 0;
    const auto pos = locate(elapsed);
    const auto &step = frames.at(pos.index);
    if (step.hold || step.colors == frames.at(pos.next).colors)
        return pos.remaining;
    return std::min(33, pos.remaining);
}

int Keyframes::paint(Frame &frame, qint64 elapsed) const
{
    if (timeline.isEmpty())
        return -1;
    const auto pos = locate(elapsed);
    const auto &from = frames.at(pos.index);
    const auto &to = frames.at(pos.next);
    const double progress = 1. - double(pos.remaining) / from.duration;
    const float amount = from.hold ? 0.f : float(from.curve.valueForProgress(progress));
    int offset = 0;
    for (const auto &key : lamps()) {
        const auto channels = [offset](const QByteArray &bytes) {
            return std::array<int, 3>{quint8(bytes[offset]), quint8(bytes[offset + 1]), quint8(bytes[offset + 2])};
        };
        const auto blended = pulseColor(channels(from.colors), channels(to.colors), amount);
        auto &rgb = frame[key.zone];
        rgb.resize(3);
        for (int c = 0; c < 3; ++c)
            rgb[c] = char(blended[c]);
        offset += 3;
    }
    return pos.index;
}
} // namespace crosspoint
