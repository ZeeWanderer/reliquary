#include "windowplacement.h"
#include <QQuickWindow>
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
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                           qEnvironmentVariable("PLACEMENT_TEST_CONFIG", config.path()));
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
        QCOMPARE(QSettings().value("windows/shelf/normalSize").toSize(), size);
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
        QCOMPARE(QSettings().value("windows/shelf/normalSize").toSize(), size);
    }

    void waylandRestart()
    {
        // Run each stage in a fresh process on the same private compositor.
        const auto phase = qEnvironmentVariable("PLACEMENT_TEST_PHASE");
        if (phase.isEmpty()) QSKIP("Run through placement_wayland");
        QCOMPARE(QGuiApplication::platformName(), "wayland");
        // Use a real role inside the disposable KWin instance.
        QGuiApplication::setDesktopFileName("tracker");
        struct Window : QQuickWindow {
            QSize firstNormal;
            bool event(QEvent *event) override
            {
                // Capture the platform transition before a queued corrective
                // resize can hide a fullscreen-sized windowed buffer.
                if (event->type() == QEvent::WindowStateChange &&
                    windowState() == Qt::WindowNoState && firstNormal.isEmpty())
                    firstNormal = size();
                return QQuickWindow::event(event);
            }
        } window;
        window.setFlags(Qt::Window | Qt::FramelessWindowHint);
        WindowPlacement state;
        const QSize opening(600, 420);
        const QSize normal(790, 530);
        state.open(&window, "test", opening);
        // The first exposure can precede KWin's session configure.
        QVERIFY(QTest::qWaitForWindowActive(&window));
        auto expected = normal;
        if (phase == "enter") {
            QSignalSpy rendered(&window, &QQuickWindow::frameSwapped);
            window.resize(normal);
            QTRY_COMPARE(window.size(), normal);
            QTRY_VERIFY(!rendered.isEmpty());
            state.toggleFullscreen();
            QTRY_VERIFY(state.fullscreen());
            QTRY_COMPARE(window.size(), window.screen()->size());
        } else if (phase == "repeat" || phase == "repeatMaximized") {
            QTRY_COMPARE(state.fullscreen(), phase == "repeat");
            QTRY_COMPARE(state.maximized(), phase == "repeatMaximized");
            QTRY_COMPARE(window.size(), window.screen()->size());
        } else if (phase == "maximize") {
            QTRY_COMPARE(window.size(), normal);
            state.toggleMaximized();
            QTRY_VERIFY(state.maximized());
            QTRY_COMPARE(window.size(), window.screen()->availableGeometry().size());
        } else if (phase == "leave" || phase == "unmaximize") {
            const bool fullscreen = phase == "leave";
            QTRY_COMPARE(state.fullscreen(), fullscreen);
            QTRY_COMPARE(state.maximized(), !fullscreen);
            QTRY_COMPARE(window.size(), window.screen()->size());
            window.firstNormal = {};
            bool framedAtDisplaySize = false;
            const auto capture = connect(&window, &QQuickWindow::afterAnimating, this, [&] {
                if (state.framed() && window.size() == window.screen()->size())
                    framedAtDisplaySize = true;
            });
            if (fullscreen) state.toggleFullscreen();
            else state.toggleMaximized();
            QTRY_VERIFY(state.framed());
            QTRY_VERIFY_WITH_TIMEOUT(!window.firstNormal.isEmpty(), 1000);
            QCOMPARE(window.firstNormal, normal);
            disconnect(capture);
            QVERIFY(!framedAtDisplaySize);
        } else if (phase == "legacy") {
            // Simulate a normal window accidentally left at display size
            // in both the old settings and KWin's own session.
            expected = window.screen()->size();
            window.resize(expected);
        } else if (phase == "recover") {
            expected = opening;
        } else {
            QCOMPARE(phase, "reopen");
            QVERIFY(state.framed());
        }
        // A single successful size comparison can precede the compositor's
        // configure. Check the settled size and what the next launch reads.
        QTest::qWait(250);
        const bool fullscreen = phase == "enter" || phase == "repeat";
        const bool maximized = phase == "maximize" || phase == "repeatMaximized";
        const bool expanded = fullscreen || maximized;
        if (!expanded) {
            QVERIFY(state.framed());
            QCOMPARE(window.size(), expected);
        } else {
            // Let KWin answer any premature request for windowed mode
            // while Qt is still delivering hide notifications. A windowed
            // configure here starts a second animation during the close.
            window.firstNormal = {};
            window.update();
            connect(&window, &QWindow::visibleChanged, &window, [&](bool visible) {
                if (visible) return;
                QGuiApplication::sync();
                QTest::qWait(50);
                // A pending application quit can destroy the surface
                // before Qt finishes hiding the last window.
                if (phase == "repeat") window.destroy();
            });
        }
        if (phase == "repeat") window.hide();
        else window.close();
        // QtTest exits directly after this slot. Flush the unmap and session
        // requests that a running application sends through its event loop.
        QGuiApplication::sync();
        if (expanded)
            QVERIFY2(window.firstNormal.isEmpty(), "Close triggered a windowed transition");
        QSettings settings;
        QCOMPARE(settings.value("windows/test/normalSize").toSize(), expected);
        QCOMPARE(settings.value("windows/test/fullscreen").toBool(), fullscreen);
        QCOMPARE(settings.value("windows/test/maximized").toBool(), maximized);
        if (phase == "legacy") {
            settings.setValue("windows/test/size", expected);
            settings.remove("windows/test/normalSize");
        }
    }

    void migration()
    {
        QWindow window;
        const auto full = window.screen()->size();
        QSettings settings;
        settings.setValue("windows/legacy/size", full);
        WindowPlacement state;
        state.open(&window, "legacy", {418, 319});
        QCOMPARE(window.size(), QSize(418, 319));
        window.close();
        QVERIFY(!settings.contains("windows/legacy/size"));
        QCOMPARE(settings.value("windows/legacy/normalSize").toSize(), QSize(418, 319));

        // A deliberate screen-sized window remains a valid normal size.
        settings.setValue("windows/legacy/normalSize", full);
        QWindow fresh;
        WindowPlacement saved;
        saved.open(&fresh, "legacy", {418, 319});
        QCOMPARE(fresh.size(), full);
        fresh.close();
    }

    void expandedOnSmallerScreen()
    {
        QWindow window;
        const auto size = window.screen()->size() + QSize(110, 50);
        QSettings settings;
        settings.setValue("windows/expanded/size", size);
        settings.setValue("windows/expanded/fullscreen", true);
        WindowPlacement state;
        state.open(&window, "expanded", {356, 294});
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.close();
        QCOMPARE(settings.value("windows/expanded/normalSize").toSize(), size);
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
        QCOMPARE(QSettings().value("windows/reader/normalSize").toSize(), QSize(430, 360));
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
        QVERIFY(!QSettings().contains("windows/panel/normalSize"));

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
