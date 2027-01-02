module;
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QVarLengthArray>
#include <algorithm>
#include <array>
#include <utility>

module crosspoint.zone:packets_p;
import crosspoint.effects;

namespace crosspoint::zone
{
struct Packet {
    int function;
    QByteArray data;
};

// A report must describe exactly the changed LEDs. A hole in the bitmap,
// a painted key or an unchanged neighbor breaks every consecutive run.
namespace
{
struct Change {
    int id, group, bits = 0;
    const QByteArray *rgb;
    std::array<int, 3> delta{};
    bool used = false;
};
using Changes = QVarLengthArray<Change, 96>;

struct Run {
    int begin = 0, length = 0;
};

struct Choice {
    std::array<Run, 3> ranges{};
    int function = 1, count = 0, start = 0;

    void consider(int fn, int size, int at)
    {
        if (size > count) {
            function = fn;
            count = size;
            start = at;
        }
    }
};

Choice choose(const Changes &changes, bool packed)
{
    Choice best;
    const int size = int(changes.size());
    if (packed) {
        // Three independent, inclusive, solid-color ranges fit in 15 bytes.
        for (int i = 0; i < size;) {
            int end = i + 1;
            while (end < size && changes[end].group == changes[i].group &&
                   changes[end].id == changes[end - 1].id + 1)
                ++end;
            Run candidate{i, end - i};
            for (auto &run : best.ranges)
                if (candidate.length > run.length)
                    std::swap(run, candidate);
            i = end;
        }
        int count = 0;
        for (const auto &run : best.ranges)
            count += run.length;
        best.consider(5, count, 0);
    }

    // One RGB triple and up to thirteen arbitrary zone IDs.
    std::array<int, 256> counts{};
    for (int i = 0; i < size; ++i) {
        const auto count = ++counts[changes[i].group];
        if (count >= 4)
            best.consider(6, count, i);
        if (count == 13)
            return best;
    }
    if (packed) {
        // No count fields. Only a complete run can use these encodings.
        int absolute = 0, four = 0, five = 0;
        for (int i = 0; i < size && best.count < 10; ++i) {
            if (i && changes[i].id != changes[i - 1].id + 1)
                absolute = four = five = 0;
            four = changes[i].bits == 4 ? four + 1 : 0;
            five = changes[i].bits ? five + 1 : 0;
            if (four >= 10)
                best.consider(4, 10, i - 9);
            if (five >= 8)
                best.consider(3, 8, i - 7);
            if (++absolute >= 5)
                best.consider(2, 5, i - 4);
        }
    }
    best.consider(1, std::min(4, size), 0);
    return best;
}

Packet take(Changes &changes, const Choice &choice)
{
    Packet packet{choice.function, {}};
    auto &bytes = packet.data;
    bytes.reserve(16);
    auto &start = changes[choice.start];
    if (choice.function == 5) {
        for (const auto &run : choice.ranges) {
            if (!run.length)
                continue;
            bytes += char(changes[run.begin].id);
            bytes += char(changes[run.begin + run.length - 1].id);
            bytes += *changes[run.begin].rgb;
            for (int i = run.begin; i < run.begin + run.length; ++i)
                changes[i].used = true;
        }
    } else if (choice.function == 6) {
        bytes += *start.rgb;
        for (auto &change : changes) {
            if (change.group != start.group)
                continue;
            change.used = true;
            bytes += char(change.id);
            if (bytes.size() == 16)
                break;
        }
    } else {
        if (choice.function != 1)
            bytes += char(start.id);
        // Functions 3 and 4 fill exactly 120 bits after the first ID.
        const int width = choice.function == 3 ? 5 : 4;
        unsigned buffer = 0;
        int bits = 0;
        for (int i = choice.start; i < choice.start + choice.count; ++i) {
            auto &change = changes[i];
            change.used = true;
            if (choice.function <= 2) {
                if (choice.function == 1)
                    bytes += char(change.id);
                bytes += *change.rgb;
            } else {
                for (auto delta : change.delta) {
                    buffer = (buffer << width) | (unsigned(delta) & ((1u << width) - 1));
                    bits += width;
                    if (bits >= 8) {
                        bits -= 8;
                        bytes += char(buffer >> bits);
                    }
                }
            }
        }
    }
    changes.erase(std::remove_if(changes.begin(), changes.end(), [](const Change &c) { return c.used; }),
                  changes.end());
    return packet;
}
} // namespace

QList<Packet> packets(const Frame &frame, const Frame &sent, bool packed, KeyLayout layout)
{
    Changes changes;
    QHash<QByteArray, int> groups;
    std::array<int, 256> sizes{};
    for (auto it = frame.cbegin(); it != frame.cend(); ++it) {
        const auto before = sent.constFind(it.key());
        if (before != sent.cend() && before.value() == it.value())
            continue;
        const auto group = groups.tryEmplace(it.value(), int(groups.size())).iterator.value();
        ++sizes[group];
        Change change{lampAddress(layout, it.key()), group, 0, &it.value()};
        if (packed && before != sent.cend()) {
            change.bits = 4;
            for (int c = 0; c < 3; ++c) {
                const int d = quint8(it.value()[c]) - quint8(before.value()[c]);
                change.delta[c] = d;
                // Prefer an absolute update to relying on unsigned wraparound.
                if (d < -16 || d > 15) {
                    change.bits = 0;
                    break;
                }
                if (d < -8 || d > 7)
                    change.bits = 5;
            }
        }
        changes.push_back(change);
    }
    // Greedy range selection can split a later repeated-color group.
    // Fall back if it would cost more than the basic absolute encoding.
    int limit = 0, singles = 0;
    for (int i = 0; i < groups.size(); ++i) {
        limit += sizes[i] / 13;
        const int rest = sizes[i] % 13;
        if (rest >= 4)
            ++limit;
        else
            singles += rest;
    }
    limit += (singles + 3) / 4;
    QList<Packet> result;
    result.reserve(limit);
    while (!changes.isEmpty()) {
        if (packed && result.size() == limit)
            return packets(frame, sent, false, layout);
        result.append(take(changes, choose(changes, packed)));
    }
    return result;
}
} // namespace crosspoint::zone
