#include "windowplacement.h"
#include <QScreen>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class PlacementTest : public QObject {
    Q_OBJECT
    QTemporaryDir config;
private slots:
    void initTestCase()
    {
        QVERIFY(config.isValid());
        QCoreApplication::setOrganizationName("WindowTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
    }

    void reopen()
    {
        const QSize size(473, 385);
        {
            QWindow window;
            WindowPlacement state;
            state.open(&window, "shelf", {320, 280});
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            window.resize(size);
            state.toggleMaximized();
            QTRY_VERIFY(state.maximized());
            state.toggleFullscreen();
            QTRY_VERIFY(state.fullscreen());
            QSignalSpy changes(&state, &WindowPlacement::modeChanged);
            state.minimize();
            QTRY_COMPARE(window.visibility(), QWindow::Minimized);
            QCOMPARE(changes.size(), 0);
            QVERIFY(!state.framed());
            QVERIFY(state.fullscreen());
            window.close();
        }
        QCOMPARE(QSettings().value("windows/shelf/size").toSize(), size);
        QWindow window;
        WindowPlacement state;
        state.open(&window, "shelf", {350, 290});
        QTRY_COMPARE(window.visibility(), QWindow::FullScreen);
        QVERIFY(!state.framed());
        state.toggleFullscreen();
        QTRY_COMPARE(window.visibility(), QWindow::Maximized);
        state.toggleMaximized();
        QTRY_COMPARE(window.visibility(), QWindow::Windowed);
        QTRY_COMPARE(window.size(), size);
        QVERIFY(state.framed());
        window.close();
    }

    void normalSize()
    {
        QWindow window;
        WindowPlacement state;
        state.setProperty("verticalMargins", 80);
        state.open(&window, "reader", {400, 380});
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.resize(430, 440);
        QTRY_COMPARE(window.size(), QSize(430, 440));
        QCoreApplication::processEvents();
        window.close();
        QCOMPARE(QSettings().value("windows/reader/size").toSize(), QSize(430, 360));
    }

    void fitting()
    {
        QSettings().setValue("windows/panel/size", QSize(60000, 4));
        QWindow window;
        window.setMinimumSize({300, 235});
        WindowPlacement state;
        state.setProperty("manual", false);
        state.open(&window, "panel", {390, 280});
        QVERIFY(state.property("manual").toBool());
        QCOMPARE(window.size(), QSize(window.screen()->availableGeometry().width(), 235));
        state.setProperty("manual", false);
        window.close();
        QVERIFY(!QSettings().contains("windows/panel/size"));

        const auto keys = QSettings().allKeys();
        QWindow demo;
        WindowPlacement sample;
        sample.open(&demo, {}, {502, 440});
        QCOMPARE(demo.size(), QSize(502, 440));
        sample.toggleMaximized();
        demo.close();
        QCOMPARE(QSettings().allKeys(), keys);
    }
};

QTEST_MAIN(PlacementTest)
#include "placement.moc"
