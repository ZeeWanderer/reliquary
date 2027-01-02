#include "desk.h"
#include <QElapsedTimer>

import crosspoint.aim;

struct Desk::Trial {
    crosspoint::aim::Trial grid;
    QElapsedTimer clock;
    Trial(double width, double height, double radius) : grid(width, height, radius) { clock.start(); }
};

QPointF Desk::beginAim(double width, double height, double radius)
{
    trial = std::make_shared<Trial>(width, height, radius);
    return trial->grid.point();
}

QVariantMap Desk::aimPress(double x, double y)
{
    if (!trial)
        return {};
    const auto click = trial->grid.press(x, y, trial->clock.elapsed());
    if (!click)
        return {};
    return {{"inside", click->inside}, {"offset", click->offset}, {"point", trial->grid.point()}};
}

void Desk::endAim()
{
    trial.reset();
}
