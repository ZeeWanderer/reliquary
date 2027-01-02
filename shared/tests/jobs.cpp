#include "sessionsettings.h"
#include "windowplacement.h"
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSemaphore>
#include <QEventLoop>
#include <QFile>
#include <QKeyEvent>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QWindow>
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <stop_token>

import reliquary.jobs;
import reliquary.settings;

using namespace reliquary::jobs;

namespace {
struct Gate {
    std::atomic_bool started=false;
    QSemaphore resume;
    void hold()
    {
        started=true;
        if (!resume.tryAcquire(1,10000)) qFatal("Storage gate timed out");
    }
};
}

class JobsTest final : public QObject {
    Q_OBJECT
    QTemporaryDir config;
private slots:
    void initTestCase()
    {
        QVERIFY(config.isValid());
        QCoreApplication::setOrganizationName("JobsTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,config.path());
        QSettings settings;
        settings.setValue("windows/cold/normalSize",QSize(508,381));
        settings.setValue("windows/coldExpanded/normalSize",QSize(510,380));
        settings.setValue("windows/coldExpanded/normalPosition","saved-position");
        settings.setValue("windows/coldFitted/normalSize",QSize(528,347));
        settings.setValue("panel/style",7);
        settings.setValue("panel/zoom",3);
    }

    void graph()
    {
        auto input=std::make_shared<int>();
        auto result=std::make_shared<std::array<int,2>>();
        auto load=[input](std::stop_token) { *input=21; return Delivery{}; };
        auto branch=[=](int i) {
            return [=](std::stop_token) { (*result)[i]=*input; return Delivery{}; };
        };
        int sum=0;
        auto join=[result,&sum](std::stop_token) {
            return [value=(*result)[0]+(*result)[1],&sum] { sum=value; };
        };
        QVERIFY(!submitGraph(this,"bad",Priority::Visible,{{"cycle",Lane::Cpu,{0},load}}));
        QVERIFY(!submitGraph(this,"bad",Priority::Visible,{{"write",Lane::Write,{},load}}));
        QVERIFY(!submitGraph(this,"bad",Priority::Visible,{
            {"unused",Lane::Io,{},load},{"output",Lane::Cpu,{},join}}));
        QVERIFY(submitGraph(this,"example",Priority::Foreground,{
            {"read",Lane::Io,{},load},{"left",Lane::Cpu,{0},branch(0)},
            {"right",Lane::Cpu,{0},branch(1)},{"sum",Lane::Cpu,{1,2},join}}));
        QTRY_COMPARE(sum,42);
    }

    void exceptionalOutcomes()
    {
        QObject receiver;
        int failures=0;
        bool fenced=false;
        std::atomic_int writes=0;
        auto failed=[&] {
            QCOMPARE(QThread::currentThread(),receiver.thread());
            ++failures;
        };
        QVERIFY(submit(&receiver,"fault.write",Lane::Write,Priority::Control,
            [&](std::stop_token) -> Delivery { ++writes; throw 1; },
            {.resource="draft",.onFailure=failed}));
        fence(&receiver,[&]{ QCOMPARE(failures,1); fenced=true; },"draft");
        QTRY_VERIFY(fenced);
        QCOMPARE(writes.load(),1);

        std::atomic_bool dependent=false;
        QVERIFY(submitGraph(&receiver,"fault.graph",Priority::Visible,{
            {"load",Lane::Io,{},[](std::stop_token) -> Delivery { throw 2; }},
            {"decode",Lane::Cpu,{0},[&](std::stop_token){ dependent=true; return Delivery{}; }}
        },{.onFailure=failed}));
        QTRY_COMPARE(failures,2);
        QVERIFY(!dependent);
        auto gate=std::make_shared<Gate>();
        QVERIFY(submit(&receiver,"fault.stale",Lane::Io,Priority::Visible,
            [gate](std::stop_token) -> Delivery { gate->hold(); throw 3; },{.resource="slow",.onFailure=failed}));
        QTRY_VERIFY(gate->started.load());
        int latest=0;
        QVERIFY(request(&receiver,"fault.stale",Lane::Io,Priority::Foreground,
            [](std::stop_token){return 42;},[&](int value){ latest=value; }));
        QTRY_COMPARE(latest,42);
        gate->resume.release();
        // A request behind the held read on its resource proves retirement.
        bool retired=false;
        QVERIFY(request(&receiver,"barrier",Lane::Io,Priority::Visible,
            [](std::stop_token){return true;},[&](bool value){ retired=value; },{.resource="slow"}));
        QTRY_VERIFY(retired);
        QCOMPARE(failures,2);
    }

    void latest()
    {
        auto gate=std::make_shared<Gate>();
        std::atomic_bool stopped=false;
        int applied=0;
        QVERIFY(submit(this,"page",Lane::Io,Priority::Visible,[&,gate](std::stop_token token) {
            gate->hold();
            stopped=token.stop_requested();
            return [&]{ applied=-1; };
        }));
        QTRY_VERIFY(gate->started.load());
        for (int i=1;i<=2000;++i) {
            QVERIFY(submit(this,"page",Lane::Io,Priority::Visible,[&,i](std::stop_token) {
                return [&,i] { applied=i; };
            }));
        }
        QTRY_COMPARE(applied,2000);
        gate->resume.release();
        QTRY_VERIFY(stopped.load());
        QCOMPARE(applied,2000);
    }

    void admissionAndPromotion()
    {
        auto gate=std::make_shared<Gate>();
        QString order;
        const auto run=[&order](QString name) {
            return [&,name](std::stop_token) { return [&,name] { order+=name; }; };
        };
        const Options resource{"test-domain"};
        QVERIFY(submit(this,"block",Lane::Io,Priority::Visible,[gate](std::stop_token) {
            gate->hold();
            return Delivery{};
        },resource));
        QTRY_VERIFY(gate->started.load());
        QVERIFY(submit(this,"adjacent",Lane::Io,Priority::Visible,run("B"),resource));
        QVERIFY(submit(this,"selected",Lane::Io,Priority::Idle,run("A"),resource));
        prioritize(this,"selected",Priority::Foreground);
        QVERIFY(!submit(this,"huge",Lane::Io,Priority::Idle,run("!"),{.bytes=1024*1024*1024}));
        QVERIFY(submit(this,"independent",Lane::Write,Priority::Control,run("W"),{"separate"}));
        QTRY_COMPARE(order,"W");
        gate->resume.release();
        QTRY_COMPARE(order,"WAB");
    }

    void closingOwner()
    {
        auto gate=std::make_shared<Gate>();
        auto window=std::make_unique<QObject>();
        QStringList writes;
        bool published=false,acknowledged=false,sentinel=false,other=false;
        for (int i=0;i<2;++i) {
            QVERIFY(submit(window.get(),"save",Lane::Write,Priority::Control,[&,gate,i](std::stop_token) {
                if (!i) gate->hold();
                writes.append(QString::number(i));
                return [&]{ published=true; };
            },{"catalogue"}));
        }
        fence(this,[&] { acknowledged=true; });
        fence(this,[&] { other=true; },"unrelated");
        QTRY_VERIFY(gate->started.load());
        window.reset();
        QTimer::singleShot(0,this,[&] { sentinel=true; });
        QTRY_VERIFY(sentinel && other);
        QVERIFY(!acknowledged);
        gate->resume.release();
        QTRY_VERIFY(acknowledged);
        QVERIFY(!published);
        QCOMPARE(writes,QStringList({"0","1"}));
    }

    void saturated()
    {
        // Commands must still be accepted when replaceable reads fill the queue.
        auto panel=std::make_unique<QObject>();
        auto idle=[](std::stop_token) { return Delivery{}; };
        int count=0;
        while (count<1000 && submit(panel.get(),QString::number(count),Lane::Io,Priority::Idle,idle)) ++count;
        QVERIFY(count>0 && count<1000);
        panel.reset();
        bool saved=false;
        QVERIFY(submit(this,"save",Lane::Write,Priority::Control,[&](std::stop_token) {
            return [&]{ saved=true; };
        }));
        QTRY_VERIFY(saved);
    }

    void stalledInput()
    {
        struct TestWindow : QWindow {
            bool handled=false;
            void keyPressEvent(QKeyEvent *) override { handled=true; }
        } window;
        auto gate=std::make_shared<Gate>();
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        bool complete=false;
        QVERIFY(submit(&window,"held",Lane::Write,Priority::Control,[&,gate](std::stop_token) {
            gate->hold();
            return [&]{ complete=true; };
        }));
        QTRY_VERIFY(gate->started.load());
        QEventLoop loop;
        int ticks=0;
        QTimer pulse;
        connect(&pulse,&QTimer::timeout,&loop,[&] {
            if (++ticks==1)
                QCoreApplication::postEvent(&window,new QKeyEvent(QEvent::KeyPress,Qt::Key_Down,Qt::NoModifier));
            if (ticks==3) window.close();
        });
        pulse.start(8);
        const auto duration=std::clamp(qEnvironmentVariableIntValue("RELIQUARY_TEST_STALL_MS"),150,6000);
        QTimer::singleShot(duration,Qt::PreciseTimer,&loop,&QEventLoop::quit);
        loop.exec();
        QVERIFY(window.handled);
        QVERIFY(ticks>3 && !window.isVisible() && !complete);
        gate->resume.release();
        QTRY_VERIFY(complete);
    }

    void coldMapAndClose()
    {
        auto gate=std::make_shared<Gate>();
        QVERIFY(submit(this,"stall",Lane::Settings,Priority::Control,[gate](std::stop_token) {
            gate->hold();
            return Delivery{};
        }));
        reliquary::startSettings();
        QVERIFY(!reliquary::adoptReadySettings());
        QTRY_VERIFY(gate->started.load());
        qmlRegisterType<SessionSettings>("Test.Settings",1,0,"SessionSettings");
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import Test.Settings
            SessionSettings { category: "panel"; property int style: 0; property int zoom: 1 }
        )",QUrl());
        std::unique_ptr<QObject> panel(component.create());
        QVERIFY2(panel,qPrintable(component.errorString()));
        QCOMPARE(panel->property("style").toInt(),0);
        QVERIFY(panel->setProperty("zoom",9));
        QWindow window;
        WindowPlacement state;
        state.open(&window,"cold",{320,280});
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.close());
        QWindow expanded, resized, fitted;
        WindowPlacement expandedState, resizedState, fittedState;
        expandedState.open(&expanded,"coldExpanded",{320,280});
        expandedState.toggleMaximized();
        QTRY_VERIFY(expandedState.maximized());
        expandedState.toggleFullscreen();
        QTRY_VERIFY(expandedState.fullscreen() && expandedState.maximized());
        QVERIFY(expanded.close());
        resizedState.open(&resized,"coldResized",{320,280});
        resized.resize(426,320);
        QTRY_COMPARE(resized.size(),QSize(426,320));
        resizedState.toggleMaximized();
        QTRY_VERIFY(resizedState.maximized());
        QVERIFY(resized.close());
        fittedState.setProperty("manual",false);
        fittedState.open(&fitted,"coldFitted",{320,280});
        fitted.resize(416,310);
        bool handled=false;
        QTimer::singleShot(0,this,[&]{ handled=true; });
        QTRY_VERIFY(handled);
        QVERIFY(!reliquary::settingsLoaded());
        gate->resume.release();
        QTRY_COMPARE(panel->property("style").toInt(),7);
        QVERIFY(fitted.close());
        QCOMPARE(panel->property("zoom").toInt(),9);
        QCOMPARE(reliquary::Settings{}.keys("panel/"),QStringList({"panel/style","panel/zoom"}));
        bool saved=false;
        reliquary::saveSettings(this,[&](bool ok){ saved=ok; });
        QTRY_VERIFY(saved);
        QCOMPARE(QSettings().value("panel/zoom").toInt(),9);
        QCOMPARE(QSettings().value("windows/cold/normalSize").toSize(),QSize(508,381));
        QCOMPARE(QSettings().value("windows/coldExpanded/normalSize").toSize(),QSize(510,380));
        QCOMPARE(QSettings().value("windows/coldExpanded/normalPosition").toString(),"saved-position");
        QVERIFY(QSettings().value("windows/coldExpanded/fullscreen").toBool());
        QVERIFY(QSettings().value("windows/coldExpanded/maximized").toBool());
        QCOMPARE(QSettings().value("windows/coldResized/normalSize").toSize(),QSize(426,320));
        QCOMPARE(QSettings().value("windows/coldFitted/normalSize").toSize(),QSize(528,347));
    }

    void settingsReceipts()
    {
        // Fail one group deletion, then submit a replacement draft before
        // either receipt can be delivered. Replaying the delete last loses it.
        reliquary::Settings settings;
        settings.setValue("draft/old",1);
        bool seeded=false;
        reliquary::saveSettings(this,[&](bool ok){ seeded=ok; });
        QTRY_VERIFY(seeded);
        QFile blocked(config.filePath("blocked"));
        QVERIFY(blocked.open(QIODevice::WriteOnly));
        blocked.close();
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,blocked.fileName());
        QList<bool> receipts;
        auto done=[&](bool ok){ receipts.append(ok); };
        settings.remove("draft");
        // Deleting a missing group alone would not cause a file write.
        settings.setValue("revision",2);
        reliquary::saveSettings(this,done);
        QVERIFY(submit(this,"restore",Lane::Settings,Priority::Control,[path=config.path()](std::stop_token) {
            QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,path);
            return Delivery{};
        }));
        settings.setValue("draft/message","new");
        reliquary::saveSettings(this,done);
        QTRY_COMPARE(receipts.size(),2);
        QCOMPARE(receipts,QList<bool>({false,true}));
        reliquary::saveSettings(this,done);
        QTRY_COMPARE(receipts.size(),3);
        QVERIFY(receipts.back());
        QCOMPARE(QSettings().value("revision").toInt(),2);
        QVERIFY(!QSettings().contains("draft/old"));
        QCOMPARE(QSettings().value("draft/message").toString(),QStringLiteral("new"));
    }

    void cleanupTestCase()
    {
        // The last placement patch still needs to fit after the event loop
        // stops delivering ordinary acknowledgements.
        auto command=[](std::stop_token) { return Delivery{}; };
        for (int i=0;i<256;++i)
            QVERIFY(submit(this,"busy",Lane::Write,Priority::Control,command));
        QVERIFY(!submit(this,"overflow",Lane::Write,Priority::Control,command));
        reliquary::Settings{}.setValue("last",42);
        drain();
        QCOMPARE(QSettings().value("last").toInt(),42);
    }
};

QTEST_MAIN(JobsTest)
#include "jobs.moc"
