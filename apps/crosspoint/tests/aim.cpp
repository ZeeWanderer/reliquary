#include <QPointF>
#include <QTest>
#include <limits>
import crosspoint.aim;

using crosspoint::aim::Trial;

class AimTest final : public QObject
{
    Q_OBJECT
private slots:
    void clickOffset()
    {
        for (const double scale : {1., 1.25, 1.5, 2.}) {
            Trial trial(400 * scale, 300 * scale, 10 * scale);
            const auto start = trial.point();
            const auto outside = trial.press(start.x() - 7 * scale, start.y() + 8 * scale, 0);
            QVERIFY(outside && !outside->inside);
            QCOMPARE(outside->offset, QPointF(-7, 8) * scale);
            QCOMPARE(trial.point(), start);
            const auto edge = trial.press(start.x() + 6 * scale, start.y() - 8 * scale, 150);
            QVERIFY(edge && edge->inside);
            QCOMPARE(edge->offset, QPointF(6, -8) * scale);
            QVERIFY(trial.point() != start);
        }
    }

    void repeatablePath()
    {
        Trial trial(608, 416, 11);
        const auto start = trial.point();
        for (int i = 0; i < 32; ++i) {
            const auto target = trial.point();
            QVERIFY(target.x() >= 11 && target.x() <= 608 - 11);
            QVERIFY(target.y() >= 11 && target.y() <= 416 - 11);
            const auto click = trial.press(target.x(), target.y(), i * 200);
            QVERIFY(click && click->inside);
            QCOMPARE(click->offset, QPointF());
            QVERIFY(trial.point() != target);
        }
        QCOMPARE(trial.point(), start);
        Trial fresh(608, 416, 11);
        QCOMPARE(fresh.point(), start);
    }

    void debounce()
    {
        Trial trial(400, 300, 10);
        QVERIFY(trial.press(200, 150, 100));
        const auto next = trial.point();
        QVERIFY(!trial.press(next.x(), next.y(), 249));
        QCOMPARE(trial.point(), next);
        QVERIFY(trial.press(next.x(), next.y(), 250));
        QVERIFY(trial.point() != next);
    }

    void invalidClicks()
    {
        const double bad = std::numeric_limits<double>::quiet_NaN();
        Trial trial(400, 300, 10);
        const auto start = trial.point();
        QVERIFY(!trial.press(bad, 150, 1));
        QVERIFY(!trial.press(200, bad, 2));
        QVERIFY(!trial.press(-1, 150, 3));
        QVERIFY(!trial.press(200, 300, 4));
        QVERIFY(!trial.press(200, 150, -1));
        QCOMPARE(trial.point(), start);
        QVERIFY(trial.press(200, 150, 5));
        QVERIFY(!Trial(400, 300, 0).press(1, 1, 0));
        QVERIFY(!Trial(400, 300, 76).press(1, 1, 0));
        QVERIFY(!Trial(bad, 300, 10).press(1, 1, 0));
    }
};

QTEST_APPLESS_MAIN(AimTest)
#include "aim.moc"
