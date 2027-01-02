module;
#include <QPointF>
#include <optional>

export module crosspoint.aim;

export namespace crosspoint::aim
{
struct Click {
    QPointF offset;
    bool inside;
};

class Trial
{
public:
    // The grid and clicks share local logical coordinates.
    Trial(double width, double height, double radius);
    QPointF point() const;
    std::optional<Click> press(double x, double y, qint64 now);

private:
    double width, height, radius;
    int position = 0;
    qint64 lastPress = -1;
};
}
