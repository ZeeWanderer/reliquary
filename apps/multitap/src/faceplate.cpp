#include "faceplate.h"

#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>

namespace
{
QPainterPath shell(QRectF r, qreal inset = 0)
{
    QPainterPath path;
    const qreal radius = qreal(Faceplate::CornerRadius) - inset;
    path.addRoundedRect(r.adjusted(inset, inset, -inset, -inset), radius, radius);
    return path;
}

QImage grain()
{
    QImage tile(128, 128, QImage::Format_ARGB32_Premultiplied);
    QRandomGenerator generator(899);
    for (int y = 0; y < tile.height(); ++y) {
        auto line = reinterpret_cast<QRgb *>(tile.scanLine(y));
        for (int x = 0; x < tile.width(); ++x) {
            const int value = generator.bounded(11) - 5;
            line[x] = value < 0 ? qRgba(0, 0, 0, -4 * value) : qRgba(value, value, value, value);
        }
    }
    return tile;
}
}

void Faceplate::paint(QPainter *p)
{
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(Qt::NoPen);
    const auto bounds = boundingRect();
    if (framed()) {
        // Extend the side walls vertically like the key caps. Shade the near
        // wall as one surface, with its brightest return at the left corner.
        p->fillPath(shell(bounds), QColor("#111117"));
        QLinearGradient wall(0, 0, width(), 0);
        const qreal corner = qreal(CornerRadius) / width();
        wall.setColorAt(0, QColor("#474751"));
        wall.setColorAt(corner, QColor("#21212a"));
        wall.setColorAt(1 - corner, QColor("#1a1a22"));
        wall.setColorAt(1, QColor("#121218"));
        p->fillPath(shell(bounds, 1), wall);
    }
    QPainterPath lid;
    if (framed()) lid = shell(bounds.adjusted(0, 0, 0, -CaseDrop), 1);
    else lid.addRect(bounds);
    QLinearGradient finish(0, 0, width(), height() * 0.68);
    finish.setColorAt(0, QColor("#585964"));
    finish.setColorAt(0.50, QColor("#3a3b45"));
    finish.setColorAt(1, QColor("#2c2c34"));
    p->fillPath(lid, finish);
    p->save();
    p->setClipPath(lid);
    if (framed()) {
        // Roll the face towards the wall, keeping the shadow inside the rim.
        for (int n = 1; n <= 6; ++n) {
            p->fillPath(lid.subtracted(lid.translated(-n * 0.75, -n)), QColor(9, 9, 15, 30));
            p->fillPath(lid.subtracted(lid.translated(n * 0.7, n)),
                        QColor(248, 248, 255, n <= 3 ? 29 : 6));
        }
    }
    static const auto tile = grain();
    p->fillPath(lid, QBrush(tile));
    p->setPen(Qt::NoPen);
    const int vents = int(width() - 148) / 7;
    QLinearGradient vent(0, 6, 0, 15);
    vent.setColorAt(0, QColor("#16161e"));
    vent.setColorAt(1, QColor("#303039"));
    for (int i = 0; i < vents; ++i) {
        const auto x = qRound((width() - 7 * vents + 3) / 2) + i * 7;
        p->setBrush(QColor(255, 255, 255, 48));
        p->drawRoundedRect(QRectF(x, 7, 4, 9), 2, 2);
        p->setBrush(vent);
        p->drawRoundedRect(QRectF(x, 6, 4, 9), 2, 2);
    }
    p->restore();

    // Both marks are skewed, with level tops and bottoms. The trailing
    // stroke of the wordmark tapers to a narrower stripe.
    p->save();
    p->setPen(Qt::NoPen);
    p->translate(29, 24);
    p->shear(-0.36, 0);
    p->translate(7.2, 0);
    for (int i = 0; i < 3; ++i)
        p->fillRect(QRectF(i * 9.3, 0, i == 2 ? 3.8 : 6.5, 20), QColor("#c4b1ff"));
    p->restore();
    p->save();
    p->setPen(Qt::NoPen);
    p->translate(width() - 171, 26);
    p->shear(-0.325, 0);
    constexpr QRgb colors[]{0xb9a0ff, 0x78d4c3, 0xffb85e, 0xf07b78};
    for (int i = 0; i < 4; ++i) {
        p->fillRect(QRectF(i * 15, 1, 11, 14), QColor(0, 0, 0, 110));
        p->fillRect(QRectF(i * 15, 0, 11, 14), QColor::fromRgb(colors[i]));
        p->fillRect(QRectF(i * 15, 0, 11, 1), QColor(255, 255, 255, 78));
    }
    p->restore();
}
