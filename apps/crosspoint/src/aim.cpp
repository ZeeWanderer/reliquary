module;
#include <QPointF>
#include <array>
#include <cmath>
#include <optional>

module crosspoint.aim;

namespace crosspoint::aim
{
namespace
{
// Repeat the same short and long moves after a speed change. Leave a
// quarter of each axis clear so the circle fits at every panel scale.
constexpr std::array<QPointF, 8> path{{
    {.50, .50}, {.75, .50}, {.25, .50}, {.25, .25},
    {.75, .75}, {.75, .25}, {.25, .75}, {.50, .75}
}};
}

Trial::Trial(double width, double height, double radius)
    : width(width), height(height), radius(radius)
{
}

QPointF Trial::point() const
{
    const auto p = path[position];
    return {width * p.x(), height * p.y()};
}

std::optional<Click> Trial::press(double x, double y, qint64 now)
{
    // Ignore the second press of a double click as the target moves.
    if (now < 0 || (lastPress >= 0 && now - lastPress < 150))
        return {};
    if (!(x >= 0 && x < width && y >= 0 && y < height && radius > 0 &&
          radius <= width / 4 && radius <= height / 4) || !std::isfinite(width) || !std::isfinite(height))
        return {};

    const auto offset = QPointF(x, y) - point();
    const bool inside = std::hypot(offset.x(), offset.y()) <= radius;
    if (inside)
        position = (position + 1) % path.size();
    lastPress = now;
    return Click{offset, inside};
}
}
