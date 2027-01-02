module;
#include <QByteArray>
#include <QString>
#include <functional>

export module crosspoint.firmware;

export namespace crosspoint::firmware
{
// HID++ 0003 GetFwInfo. The receiver and its children have separate
// transports, but use the same entity layout and packed decimal digits.
constexpr bool validCount(int count)
{
    return count >= 1 && count <= 16;
}

QString application(int count, const std::function<QByteArray(int)> &read)
{
    if (!validCount(count))
        return {};
    for (int i = 0; i < count; ++i) {
        const auto entity = read(i);
        if (entity.size() != 16)
            return {};
        if ((entity[0] & 0xf) != 0 || !(entity[8] & 1))
            continue;
        const auto digits = entity.mid(4, 4).toHex();
        bool bcd = false;
        const int value = digits.toInt(&bcd);
        if (!bcd || !value)
            return {};
        return QStringLiteral("%1.%2.%3").arg(value / 1000000).arg(value / 10000 % 100).arg(value % 10000);
    }
    return {};
}
}
