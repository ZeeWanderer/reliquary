#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QVariantMap>
#include <functional>
#include <linux/input-event-codes.h>
#include <memory>
#include <utility>
import crosspoint.dispatch;
import crosspoint.scripts;
import crosspoint.livescript;
import crosspoint.assignments;

using crosspoint::actions::Dispatcher;
using crosspoint::actions::Wheel;

namespace
{
const auto launchId = QStringLiteral("fb3141bb-d80c-4138-b72c-aeab001287c6");
const auto secondId = QStringLiteral("310a7163-18c0-4677-8370-27f7ac36d01a");

crosspoint::actions::Step launchStep(const QString &id, int pause = 0, bool repeat = false)
{
    return {{}, 0, pause, Wheel::None, crosspoint::actions::Actuation::Tap, {}, id, repeat};
}

struct LaunchLog {
    QList<QStringList> checks;
    QStringList attempts, sources;
    QList<quint64> tickets, cancelled;
    bool rejectCheck = false, rejectLaunch = false, defer = false;

    void attach(Dispatcher &out)
    {
        out.setExternalOutput([this, &out](const QString &unit, const QStringList &ids,
                                           quint64 check, qint64 now) {
            sources.append(unit);
            checks.append(ids);
            Dispatcher::Launch launch;
            if (!rejectCheck) {
                launch = [this, unit, &out](const QString &id, quint64 ticket, qint64 started) {
                    sources.append(unit);
                    attempts.append(id);
                    tickets.append(ticket);
                    if (!defer)
                        out.finishLaunch(ticket, !rejectLaunch, started);
                    return true;
                };
            }
            QVERIFY(out.finishCheck(check, std::move(launch), now));
        }, [this, &out](quint64 ticket) {
            cancelled.append(ticket);
            QVERIFY(!out.awaitingLaunch(ticket));
            out.finishLaunch(ticket, true, 0);
        });
    }
};

crosspoint::actions::Step down(int code, int pause)
{
    return {{code}, 0, pause, Wheel::None, crosspoint::actions::Actuation::Down};
}

crosspoint::actions::Step up(int code, int pause = 0)
{
    return {{code}, 0, pause, Wheel::None, crosspoint::actions::Actuation::Up};
}

crosspoint::actions::Step textBlock(const QString &text, int pause = 0)
{
    return {{}, 0, pause, Wheel::None, crosspoint::actions::Actuation::Tap, text};
}

// Explicit raw buttons give DPI and selector tests a map with no virtual
// clicks. The ordinary software profile includes navigation and tilt.
auto rawMouse(QVariantMap overrides)
{
    QVariantMap values{{"g3", "native"}, {"g4", "native"}, {"g5", "native"}, {"g9", "native"},
                       {"tiltLeft", "native"}, {"tiltRight", "native"}};
    values.insert(overrides);
    return crosspoint::actions::compile(values, true);
}

// A failed send is ambiguous. Record the event even if the caller receives
// an error so tests can assert that a possible press was released.
struct Trace {
    QList<int> keys, buttons, events;
    QList<Wheel> ticks;
    QList<std::pair<int, int>> moves;
    bool failMotion = false;
    int opens = 0, closes = 0, failAt = 0, failScrollAt = 0;
    bool unavailable = false;
};

struct Recorder final : Dispatcher::Sink {
    explicit Recorder(Trace &log) : trace(log) {}
    Trace &trace;

    QString open(const QList<int> &keys, const QList<int> &buttons) override
    {
        ++trace.opens;
        trace.keys = keys;
        trace.buttons = buttons;
        return trace.unavailable ? QStringLiteral("Unavailable") : QString{};
    }
    bool send(int code, bool down) override
    {
        trace.events.append(down ? code : -code);
        return trace.events.size() != trace.failAt;
    }
    bool moveRelative(int dx, int dy) override
    {
        trace.moves.append({dx, dy});
        return !trace.failMotion;
    }
    bool scroll(Wheel direction) override
    {
        trace.ticks.append(direction);
        return trace.ticks.size() != trace.failScrollAt;
    }
    void close() override { ++trace.closes; }
};
}

class DispatchTest final : public QObject
{
    Q_OBJECT
private slots:
    void cleanupTestCase()
    {
        // Deactivation finishes asynchronously after the last output owner
        // has retired. Keep the event loop alive through process cleanup.
        QTRY_VERIFY(QCoreApplication::instance()->findChildren<QProcess *>().isEmpty());
    }

    void scriptEdges()
    {
        using namespace crosspoint::actions;
        const auto row = compile({{"assign:F1","layer"},{"assign:F2","script"},{"layer:F3","script"}},false);
        QVERIFY(row);
        QCOMPARE(row->scriptControls(false),QStringList({"assign:F2","layer:F3"}));
        Held held;
        const auto first = held.update(5,*row,true);
        QCOMPARE(first.size(),1);
        QCOMPARE(first.first().bit,4);
        QCOMPARE(first.first().script,1);
        QVERIFY(held.update(5,*row,true).isEmpty());
        QVERIFY(held.update(4,*row,true).isEmpty());
        QCOMPARE(held.update(0,*row,true).value(0).script,-1);
        QCOMPARE(held.update(2,*row,true).value(0).script,1);
        held.cancel();
        QVERIFY(held.update(2,*row,true).isEmpty());
        QVERIFY(held.update(0,*row,true).isEmpty());
        auto mouse = compile({{"g4","script"},{"layer:g5","script"}},true);
        QVERIFY(mouse);
        QCOMPARE(mouse->scriptControls(true),QStringList{"g4"});
        QCOMPARE(held.update(8,*mouse,true).value(0).script,1);
        QCOMPARE(held.update(0,*mouse,true).value(0).script,-1);
    }

    void scriptMouseReports()
    {
        using namespace crosspoint::actions;
        using namespace crosspoint::scripts;
        const QStringList order{"g3","g4","g6","g5","tiltLeft","tiltRight","g9","g8","g7"};
        QVariantMap values;
        for (const auto &field : order) values[field] = "script";
        const auto map = compile(values, true);
        QVERIFY(map);
        for (int n = 3; n <= 11; ++n) {
            const auto individual = compile({{order[n-3], "script"}}, true);
            QVERIFY(individual);
            Held held;
            const auto event = held.update(1 << (n-1), *individual, true);
            QCOMPARE(event.size(), 1);
            QCOMPARE(event.first().script, 1);
            QCOMPARE(scriptNumber(event.first().bit), n);
        }
        // Mixed reports from the 8110 replay. The wheel press and right
        // click both use number 3 in their respective APIs.
        Trace trace;
        Dispatcher out(std::make_unique<Recorder>(trace));
        QVERIFY(out.start());
        QString issue;
        Program grant{"example","Controls", R"lua(
            local expected = {3,5,7,9,11,-3,4,-5,6,-7,8,-9,10,-11,-4,-6,-8,-10}
            local i = 0
            function OnEvent(event, arg, family)
                if not arg then return end
                i = i + 1
                local down = event == "MOUSE_BUTTON_PRESSED"
                assert(family == "mouse" and expected[i] == (down and arg or -arg))
                if i == 1 then
                    assert(not IsMouseButtonPressed(3))
                    PressMouseButton(3)
                end
                assert(IsMouseButtonPressed(3))
                if i == #expected then ReleaseMouseButton(3) end
            end
        )lua", map->scriptControls(true), true, crosspoint::scripts::Buttons};
        Run run(out, grant, []{return true;}, [&](QString error, QString, bool){issue=error;});
        run.start();
        Held held;
        for (const int mask : {0x554,0x554,0x2a8,0}) {
            for (const auto &edge : held.update(mask,*map,true)) {
                QVERIFY(edge.script);
                run.edge(scriptNumber(edge.bit), edge.script > 0);
            }
        }
        QTRY_VERIFY(!issue.isEmpty() || trace.events.size() >= 2);
        QCOMPARE(issue, QString{});
        QCOMPARE(trace.events, QList<int>({BTN_RIGHT,-BTN_RIGHT}));
        QVERIFY(run.stop());
    }

    void liveScript()
    {
        using namespace crosspoint::scripts;
        Trace trace;
        Dispatcher out(std::make_unique<Recorder>(trace));
        QVERIFY(out.start());
        QVERIFY(out.set("other",1,{KEY_LEFTCTRL}));
        QString log, issue;
        bool authorized = true;
        Program grant{"example", "Test", R"lua(
            local prior=0
            function OnEvent(event, arg, family)
                if event=="G_PRESSED" then
                    assert(family=="kb" and arg==2)
                    prior=arg
                    PressKey("lctrl","a")
                    Sleep(20)
                    ReleaseKey("a")
                    MoveMouseWheel(-2)
                elseif event=="G_RELEASED" then
                    assert(prior==arg)
                    PressAndReleaseHidKey(5)
                    PressMouseButton(3)
                    OutputLogMessage("PressKey(c)")
                end
            end)lua", {"assign:F2"}, false, Keys | Buttons | crosspoint::scripts::Wheel};
        Run script(out,grant,[&]{return authorized;},[&](QString error,QString text,bool){issue=error;log=text;});
        script.start();
        script.recheck(true);
        QVERIFY(script.checking());
        script.edge(2,false); // a previous run owned the press
        script.edge(2,true);
        script.edge(2,true); // duplicate report
        QTest::qWait(50);
        QCOMPARE(trace.events,QList<int>{KEY_LEFTCTRL});
        script.recheck(false);
        QVERIFY(!script.checking());
        script.edge(2,false);
        QTRY_VERIFY(!issue.isEmpty() || trace.events.size()>=6);
        QCOMPARE(issue,QString{});
        QCOMPARE(trace.events,QList<int>({KEY_LEFTCTRL,KEY_A,-KEY_A,KEY_B,-KEY_B,BTN_RIGHT}));
        QCOMPARE(trace.ticks,QList<crosspoint::actions::Wheel>({crosspoint::actions::Wheel::Down,crosspoint::actions::Wheel::Down}));
        QVERIFY(log.contains("PressKey(c)"));
        QVERIFY(script.stop());
        QCOMPARE(trace.events.last(),-BTN_RIGHT);
        QVERIFY(!trace.events.contains(-KEY_LEFTCTRL));
        QVERIFY(out.release("other"));
        QCOMPARE(trace.events.last(),-KEY_LEFTCTRL);
        QTest::qWait(10);
    }

    void scriptMotion()
    {
        using namespace crosspoint::scripts;
        Trace trace;
        Dispatcher out(std::make_unique<Recorder>(trace));
        QVERIFY(out.start());
        QString issue;
        bool current = true;
        const auto ready = [&] { return current; };
        const auto report = [&](QString error, QString, bool) { issue = error; };
        Program grant{"example", "Test", R"(
            function OnEvent(event)
                if event == "G_PRESSED" then
                    PressKey("a")
                    Sleep(20)
                    MoveMouseRelative(-180, 75)
                end
            end)", {"assign:F2"}, false, Keys | Buttons | crosspoint::scripts::Wheel};
        Run denied(out, grant, ready, report);
        denied.start();
        denied.edge(2, true);
        QTRY_VERIFY(!denied.running());
        QVERIFY(issue.contains("unavailable"));
        QVERIFY(trace.events.isEmpty() && trace.moves.isEmpty());

        grant.outputs = Motion;
        grant.source = R"(
            function OnEvent(event)
                if event == "G_PRESSED" then
                    MoveMouseRelative(-180, 75)
                    MoveMouseRelative(0, 0)
                    Sleep(200)
                    MoveMouseRelative(3, -7)
                end
            end)";
        issue.clear();
        Run allowed(out, grant, ready, report);
        allowed.start();
        allowed.edge(2, true);
        QTRY_COMPARE(trace.moves.size(), 1);
        QCOMPARE(trace.moves.first(), std::make_pair(-180, 75));
        current = false;
        QTRY_VERIFY(!allowed.running());
        QVERIFY(issue.contains("changed"));
        QCOMPARE(trace.moves.size(), 1);

        current = true;
        trace.failMotion = true;
        Run failed(out, grant, ready, report);
        failed.start();
        failed.edge(2, true);
        QTRY_VERIFY(!failed.running());
        QVERIFY(issue.contains("Pointer motion failed"));
        QCOMPARE(trace.moves.size(), 2);
        QVERIFY(trace.closes > 0);
    }

    void scriptMacros()
    {
        using namespace crosspoint::scripts;
        using crosspoint::actions::Mode;
        Trace trace;
        Dispatcher out(std::make_unique<Recorder>(trace));
        QVERIFY(out.start());
        QString issue;
        bool current = true;
        auto valid = [&]{ return current; };
        auto report = [&](QString error,QString,bool){issue = error;};
        auto slot = std::make_shared<QString>();
        Program grant{"id","Test",R"(
            function OnEvent(event, arg)
                if event == "G_PRESSED" then
                    if arg == 1 then PlayMacro("一") PlayMacro("Other") PlayMacro("一")
                    elseif arg == 2 then PressMacro("Sequence")
                    elseif arg == 3 then PressKey("lctrl") PlayMacro("Other") AbortMacro()
                    elseif arg == 4 then PlayMacro("Other")
                    elseif arg == 5 then PlayMacro("Hold")
                    elseif arg == 6 then PressMacro("Hold")
                    elseif arg == 7 then PlayMacro("Toggle")
                    elseif arg == 8 then PressMacro("Press only") PlayMacro("Other")
                    end
                elseif event == "G_RELEASED" then
                    if arg == 2 then ReleaseMacro("Sequence")
                    elseif arg == 3 then ReleaseKey("lctrl")
                    elseif arg == 6 then ReleaseMacro("Hold")
                    elseif arg == 8 then ReleaseMacro("Press only") end
                end
            end)",{"assign:F1"},false,Keys};
        grant.macros["一"] = {Mode::Once,{{{KEY_A},25,0}}};
        grant.macros["Other"] = {Mode::Once,{{{KEY_LEFTCTRL,KEY_B},300,0}}};
        grant.macros["Sequence"] = {Mode::Sequence,{down(KEY_C,0)}, {}, {up(KEY_C)}};
        grant.macros["Hold"] = {Mode::Repeat,{{{KEY_D},25,25}}};
        grant.macros["Toggle"] = {Mode::Toggle,{{{KEY_E},25,25}}};
        grant.macros["Press only"] = {Mode::Sequence,{{{KEY_F},0,0}}};
        Run run(out,grant,valid,report,slot);
        run.start();
        run.edge(1,true);
        QTRY_COMPARE(trace.events.size(),4);
        QCOMPARE(trace.events,QList<int>({KEY_A,-KEY_A,KEY_A,-KEY_A}));
        QVERIFY(run.playingName().isEmpty());
        trace.events.clear();
        run.edge(8,true);
        QTRY_COMPARE(trace.events,QList<int>({KEY_F,-KEY_F}));
        QCOMPARE(run.playingName(),"Press only");
        run.edge(8,false);
        QTRY_VERIFY(run.playingName().isEmpty());
        QCOMPARE(trace.events,QList<int>({KEY_F,-KEY_F}));
        QVERIFY(slot->isEmpty());
        trace.events.clear();
        run.edge(2,true);
        QTRY_COMPARE(trace.events,QList<int>{KEY_C});
        QCOMPARE(run.playingName(),"Sequence");
        // Activation and abort by a different script cannot steal the slot.
        auto competitor = grant;
        competitor.source = R"(function OnEvent(event) PlayMacro("一") AbortMacro() OutputLogMessage("ok") end)";
        QString result;
        Run other(out,competitor,valid,[&](QString,QString log,bool){if (!log.isEmpty()) result=log;},slot);
        other.start();
        QTRY_VERIFY(result.contains("ok"));
        QVERIFY(other.stop());
        run.edge(2,false);
        QTRY_COMPARE(trace.events,QList<int>({KEY_C,-KEY_C}));
        trace.events.clear();
        run.edge(3,true);
        QTRY_COMPARE(trace.events,QList<int>({KEY_LEFTCTRL,KEY_B,-KEY_B}));
        run.edge(3,false);
        QTRY_COMPARE(trace.events.last(),-KEY_LEFTCTRL);
        trace.events.clear();
        run.edge(5,true);
        QTRY_COMPARE(trace.events,QList<int>({KEY_D,-KEY_D}));
        QTRY_VERIFY(run.playingName().isEmpty());
        for (int number : {6,7}) {
            trace.events.clear();
            run.edge(number,true);
            QTRY_VERIFY(trace.events.size()>=3);
            run.edge(number,false);
            if (number == 7) run.edge(number,true);
            QTRY_VERIFY(run.playingName().isEmpty());
            QCOMPARE(trace.events.size()%2,0);
        }
        trace.events.clear();
        run.edge(4,true);
        QTRY_COMPARE(trace.events.size(),2);
        run.recheck(true);
        QTest::qWait(340);
        QCOMPARE(trace.events.size(),2);
        run.recheck(false);
        QTRY_COMPARE(trace.events.size(),4);
        trace.events.clear();
        run.edge(4,false);
        run.edge(4,true);
        QTRY_COMPARE(trace.events.size(),2);
        QVERIFY(run.stopMacros());
        QCOMPARE(trace.events,QList<int>({KEY_LEFTCTRL,KEY_B,-KEY_B,-KEY_LEFTCTRL}));
        QVERIFY(run.playingName().isEmpty() && run.running() && issue.isEmpty());
        trace.events.clear();
        run.edge(4,false);
        run.edge(4,true);
        QTRY_COMPARE(trace.events.size(),2);
        current = false;
        QTRY_VERIFY(!run.running());
        QVERIFY(slot->isEmpty());
        QCOMPARE(trace.events,QList<int>({KEY_LEFTCTRL,KEY_B,-KEY_B,-KEY_LEFTCTRL}));
        QCOMPARE(trace.opens,1);
    }

    void scriptMacroDenied()
    {
        using namespace crosspoint::scripts;
        using crosspoint::actions::Mode;
        Trace trace;
        Dispatcher out(std::make_unique<Recorder>(trace));
        QVERIFY(out.start());
        Program grant{"id","Test",{},{"assign:F2"},false,Keys};
        grant.macros["Run"] = {Mode::Once,{{{KEY_A},25,0}}};
        grant.macros["Other"] = {Mode::Once,{{{BTN_LEFT},25,0}}};
        grant.macros["Launch"] = {Mode::Once,{launchStep(launchId)}};
        for (QString name : {"run","Other","Launch","missing"}) {
            grant.source = "function OnEvent() PressKey('b') Sleep(25) PlayMacro('" + name + "') end";
            QString issue;
            Run rejected(out,grant,[]{return true;},[&](QString error,QString,bool){issue=error;});
            rejected.start();
            QTRY_VERIFY(!rejected.running());
            QVERIFY(issue.contains("macro"));
            QVERIFY(trace.events.isEmpty());
        }
    }

    void scriptKeyNames()
    {
        using namespace crosspoint::scripts;
        Trace trace;
        Dispatcher out(std::make_unique<Recorder>(trace));
        QVERIFY(out.start());
        QString issue;
        Program grant{"example","Keys",R"lua(
            function OnEvent(event)
                if event ~= "PROFILE_ACTIVATED" then return end
                PressAndReleaseKey("f13","f24","numenter","num0","rgui","appkey","non_us_slash","pause")
                PressAndReleaseKey(0x64,0x76,0x11c,0x52,0x15c,0x15d,0x56,0x146)
                PressAndReleaseHidKey(104,115,88,98,231,101,100,72)
            end
        )lua", {"assign:F1"}, false, Keys};
        Run run(out,grant,[]{return true;},[&](QString error,QString,bool){issue=error;});
        run.start();
        QList<int> expected;
        for (int i=0; i<3; ++i) {
            for (const int code : {KEY_F13,KEY_F24,KEY_KPENTER,KEY_KP0,KEY_RIGHTMETA,KEY_COMPOSE,KEY_102ND,KEY_PAUSE})
                expected << code << -code;
        }
        QTRY_VERIFY(!issue.isEmpty() || trace.events.size() >= expected.size());
        QCOMPARE(issue,QString{});
        QCOMPARE(trace.events,expected);
        QVERIFY(run.stop());
    }

    void scriptStops()
    {
        using namespace crosspoint::scripts;
        Trace trace;
        Dispatcher out(std::make_unique<Recorder>(trace));
        QVERIFY(out.start());
        QString issue;
        bool current = true;
        const auto ready = [&]{return current;};
        const auto report = [&](QString error,QString,bool){issue=error;};
        Program grant{"example","Test",R"(
            function OnEvent(event, arg)
                if event=="MOUSE_BUTTON_PRESSED" then
                    assert(arg==5 and not IsMouseButtonPressed(arg))
                    PressKey("a")
                    PressMouseButton(1)
                end
            end)",{"g5"},true,Keys};
        Run forbidden(out,grant,ready,report);
        forbidden.start();
        forbidden.edge(5,true);
        QTRY_VERIFY(!forbidden.running());
        QVERIFY(issue.contains("unavailable"));
        QVERIFY(trace.events.isEmpty()); // preflight the entire event
        for (bool stop : {true,false}) {
            issue.clear();
            trace.events.clear();
            current = true;
            grant.source = R"(
                function OnEvent(event)
                    if event=="MOUSE_BUTTON_PRESSED" then
                        PressKey(30)
                        Sleep(150)
                        PressKey("c")
                    end
                end)";
            Run interrupted(out,grant,ready,report);
            interrupted.start();
            interrupted.edge(5,true);
            QTRY_COMPARE(trace.events,QList<int>{KEY_A});
            if (stop) QVERIFY(interrupted.stop());
            else current = false;
            QTRY_VERIFY(!interrupted.running());
            QCOMPARE(trace.events,QList<int>({KEY_A,-KEY_A}));
            interrupted.edge(5,false);
            QVERIFY(stop ? issue.isEmpty() : issue.contains("changed"));
        }
        current = true;
        trace.events.clear();
        issue.clear();
        grant.source = "function OnEvent(ev) if ev=='PROFILE_ACTIVATED' then PressKey('a') else PressKey('b') end end";
        Run stale(out,grant,ready,report);
        stale.start();
        QTRY_COMPARE(trace.events,QList<int>{KEY_A});
        stale.recheck(true);
        stale.edge(5,true);
        QTRY_VERIFY(!stale.running());
        QVERIFY(issue.contains("verify"));
        QCOMPARE(trace.events,QList<int>({KEY_A,-KEY_A}));
        issue.clear();
        grant.source = "function OnEvent(ev) if ev=='PROFILE_ACTIVATED' then PressKey('a') else error('failure') end end";
        Run crashed(out,grant,ready,report);
        crashed.start();
        QTRY_COMPARE(trace.events.last(),KEY_A);
        crashed.edge(5,true);
        QTRY_VERIFY(!crashed.running());
        QCOMPARE(trace.events.last(),-KEY_A);
        QVERIFY(issue.contains("failure"));
    }

    void protocol()
    {
        using namespace crosspoint::actions;
        QByteArray writes;
        int count = 12;
        const Exchange transport = [&](int index, int fn, const QByteArray &args) -> QByteArray {
            if (index == 0 && !fn && args.toHex() == "8010")
                return QByteArray(1, 17).leftJustified(16, 0);
            if (index == 17 && !fn && args.isEmpty())
                return QByteArray(1, char(count)).leftJustified(16, 0);
            if (index == 17 && fn == 2)
                writes += args;
            return QByteArray(16, 0);
        };
        const RowControl row{transport, [] { return true; }};
        QCOMPARE(row.inspect(), 17);
        QVERIFY(writes.isEmpty());
        Diversion lease;
        lease.start(row, [] { return true; });
        QCOMPARE(lease.active(), 17);
        lease.stop(row);
        QVERIFY(!lease.active() && !lease.pending());
        QCOMPARE(writes.toHex(), "0100");
        count = 11;
        QVERIFY_THROWS_EXCEPTION(QString, row.inspect());
        auto packet = QByteArray::fromHex("11ff11000108").leftJustified(20, 0);
        QCOMPARE(report(packet, 17, 0xff), 2049);
        QCOMPARE(report(packet.left(7), 17, 0xff), MalformedRow);
        QCOMPARE(report(packet, 18, 0xff), IgnoreRow);
        packet[1] = 2;
        QCOMPARE(report(packet, 17, 0xff), IgnoreRow);
        QCOMPARE(report(packet, 17, 1), IgnoreRow);
        QCOMPARE(report(packet, 17, 2), 2049);
        packet[1] = 6;
        QCOMPARE(report(packet, 17, 6), 2049);
        packet[1] = 2;
        packet[3] = 1;
        QCOMPARE(report(packet, 17, 2), IgnoreRow);
        packet[3] = 0;
        packet[5] = 16;
        QCOMPARE(report(packet, 17, 2), MalformedRow);
        for (const auto code : {0x40, 0x41}) {
            auto notice = QByteArray::fromHex("10020000000000");
            notice[2] = char(code);
            QCOMPARE(report(notice, 17, 2), DisconnectedRow);
            QCOMPARE(report(notice, 17, 3), IgnoreRow);
            notice[1] = char(0xff);
            QCOMPARE(report(notice, 17, 0xff), IgnoreRow);
        }
    }
    void unconfirmedDiversion()
    {
        using namespace crosspoint::actions;
        Diversion lease;
        QByteArray attempts;
        bool rejectEnable = false, rejectStop = true;
        const Exchange transport = [&](int index, int fn, const QByteArray &args) {
            if (!fn)
                return QByteArray(1, index ? 12 : 8).leftJustified(16, 0);
            attempts += args;
            if (args[0] ? rejectEnable : rejectStop)
                throw QStringLiteral("No reply");
            return QByteArray(16, 0);
        };
        const RowControl row{transport, [] { return true; }};
        const auto ready = [] { return true; };
        lease.start(row, ready);
        QVERIFY_THROWS_EXCEPTION(QString, lease.stop(row));
        QVERIFY(lease.pending());
        QCOMPARE(lease.active(), 0);
        QVERIFY_THROWS_EXCEPTION(QString, lease.start(row, ready));
        QCOMPARE(attempts.toHex(), "0100");
        rejectStop = false;
        lease.stop(row);
        QVERIFY(!lease.pending());
        rejectEnable = true;
        QVERIFY_THROWS_EXCEPTION(QString, lease.start(row, ready));
        QCOMPARE(attempts.toHex(), "0100000100");
        QVERIFY(!lease.pending() && !lease.active());
        rejectStop = true;
        QVERIFY_THROWS_EXCEPTION(QString, lease.start(row, ready));
        QVERIFY(lease.pending() && !lease.active());
        QCOMPARE(attempts.toHex(), "01000001000100");
    }
    void rowIdentity()
    {
        using namespace crosspoint::actions;
        Diversion lease;
        bool same = false, lost = false;
        int feature = 8, count = 12, reads = 0;
        QByteArray writes;
        const Exchange transport = [&](int index, int fn, const QByteArray &args) {
            if (!fn) {
                ++reads;
                return QByteArray(1, char(index ? count : feature)).leftJustified(16, 0);
            }
            writes += args;
            if (lost && args[0]) {
                same = false;
                throw QStringLiteral("Lost acknowledgement");
            }
            return QByteArray(16, 0);
        };
        const RowControl row{transport, [&] { return same; }};
        const auto ready = [] { return true; };
        QVERIFY_THROWS_EXCEPTION(QString, lease.start(row, ready));
        QCOMPARE(reads, 0);
        same = true;
        feature = 255;
        QVERIFY_THROWS_EXCEPTION(QString, lease.start(row, ready));
        QCOMPARE(reads, 1);
        feature = 8;
        lease.start(row, [] { return false; });
        QVERIFY(!lease.pending() && !lease.active() && writes.isEmpty());
        lease.start(row, ready);
        same = false;
        QVERIFY_THROWS_EXCEPTION(QString, lease.stop(row));
        QVERIFY(lease.pending() && !lease.active());
        same = true;
        QVERIFY_THROWS_EXCEPTION(QString, lease.start(row, ready));
        feature = 9;
        QVERIFY_THROWS_EXCEPTION(QString, lease.stop(row));
        feature = 8;
        count = 11;
        QVERIFY_THROWS_EXCEPTION(QString, lease.stop(row));
        QVERIFY(lease.pending() && !lease.active());
        QCOMPARE(writes.toHex(), "01");
        count = 12;
        lease.stop(row);
        lost = true;
        QVERIFY_THROWS_EXCEPTION(QString, lease.start(row, ready));
        QVERIFY(lease.pending() && !lease.active());
        QCOMPARE(writes.toHex(), "010001");
        same = true;
        lease.stop(row);
        QCOMPARE(writes.toHex(), "01000100");
        QVERIFY(!lease.pending() && !lease.active());
    }
    void gameShortcuts()
    {
        using namespace crosspoint::actions;
        QCOMPARE(commandAction("LCTRL+LSHIFT+F"), "Ctrl+Shift+key:F");
        QCOMPARE(commandAction("NUM4"), "key:NUM4");
        QCOMPARE(commandAction("NUM4+LCTRL"), "Ctrl+key:NUM4");
        QCOMPARE(commandAction("Q+UP+RCTRL"), "chord:RCTRL+Q+UP");
        QVERIFY(!validChord({KEY_RIGHTCTRL, KEY_W, KEY_MUTE}));
        QVERIFY(!validChord({KEY_A, KEY_LEFTSHIFT}));
        for (const auto *bad : {"", "Q+Q", "FN", "LCTRL+LCTRL", "G+RSHIFT+BAD",
                                "X+mouse:left", "A+B+C+D+E+F", "LALT++P"})
            QVERIFY2(commandAction(bad).isEmpty(), bad);
        QVERIFY(!valid("assign:F1", "chord:Q+Q"));
        const auto keys = commandAction("RSHIFT+NUMENTER");
        QCOMPARE(keys, "chord:RSHIFT+NUMENTER");
        QCOMPARE(label(keys), "RSHIFT+NUMENTER");
        const auto map = compile({{"assign:F1", keys}, {"assign:F2", commandAction("Q+UP")}}, false);
        QVERIFY(map);
        Held state;
        Trace trace;
        Dispatcher sink(std::make_unique<Recorder>(trace));
        QVERIFY(sink.start());
        for (const int mask : {1, 0, 2, 0})
            for (const auto &edge : state.update(mask, *map, true))
                QVERIFY(sink.set("board", edge.bit, edge.codes));
        QCOMPARE(trace.events, QList<int>({KEY_RIGHTSHIFT, KEY_KPENTER, -KEY_KPENTER, -KEY_RIGHTSHIFT,
                                           KEY_Q, KEY_UP, -KEY_UP, -KEY_Q}));
    }
    void layers()
    {
        using namespace crosspoint::actions;
        const auto map = compile({{"assign:F1", "layer"}, {"assign:F2", "Ctrl+key:A"},
            {"layer:F2", "Shift+key:B"}, {"assign:F3", "off"}, {"assign:F4", "media:play"}}, false);
        QVERIFY(map && map->custom);
        QVERIFY(!compile({}, false)->custom);
        QVERIFY(!compile({{"assign:F1", "key:BAD"}}, false));
        Held state;
        Trace t;
        Dispatcher sink(std::make_unique<Recorder>(t));
        QVERIFY(sink.start());
        const auto event = [&](int mask, bool enabled = true) {
            for (const auto &edge : state.update(mask, *map, enabled))
                QVERIFY(sink.set("board", edge.bit, edge.codes));
        };
        event(3);
        event(3);
        event(2);
        event(0);
        QCOMPARE(t.events, QList<int>({KEY_LEFTSHIFT, KEY_B, -KEY_B, -KEY_LEFTSHIFT}));
        t.events.clear();
        event(13);
        event(13);
        event(0);
        QCOMPARE(t.events, QList<int>({KEY_PLAYPAUSE, -KEY_PLAYPAUSE}));
        t.events.clear();
        event(2049);
        event(0);
        QCOMPARE(t.events, QList<int>({KEY_F12, -KEY_F12}));
        t.events.clear();
        event(2);
        state.cancel();
        sink.release("board");
        event(2);
        event(0);
        event(2, false);
        event(2);
        event(0);
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A, -KEY_A, -KEY_LEFTCTRL}));
        const auto mouse = compile({{"g8","key:A"}, {"g7","mouse:back"}, {"g6","shift"}}, true);
        QVERIFY(mouse && mouse->custom);
        QCOMPARE(state.update(0x210, *mouse, true), QList<Edge>({{0x200, {KEY_A}}}));
        QCOMPARE(state.update(0x410, *mouse, true), QList<Edge>({{0x200, {}}, {0x400, {BTN_SIDE}}}));
    }
    void profileCycleValidation()
    {
        using namespace crosspoint::actions;
        QCOMPARE(label("profileCycle"), QStringLiteral("Profile Cycle"));
        QCOMPARE(label("cycle"), QStringLiteral("Cycle DPI"));
        QCOMPARE(label("down"), QStringLiteral("DPI −"));
        QCOMPARE(label("up"), QStringLiteral("DPI +"));
        QVERIFY(!valid("assign:F0", "profileCycle"));
        QVERIFY(!valid("g6", "Ctrl+profileCycle"));
        QVERIFY(!compile({{"assign:F1", "Shift+profileCycle"}}, false));
        const auto step = [](const QString &action) {
            return QJsonObject{{"action", action}, {"hold", 50}, {"pause", 0}};
        };
        QJsonObject definition{{"type", "macro"}, {"name", "Cycle"}, {"mode", "once"}, {"delay", 0},
                               {"press", QJsonArray{step("key:A")}}, {"hold", QJsonArray{}},
                               {"release", QJsonArray{}}};
        QVERIFY(macro(definition));
        definition["press"] = QJsonArray{step("key:A"), step("profileCycle")};
        QVERIFY(!macro(definition));
    }
    void profileCyclePress()
    {
        using namespace crosspoint::actions;
        const auto primary = compile({{"assign:F2", "profileCycle"}}, false);
        const auto shifted = compile({{"assign:F1", "layer"}, {"layer:F2", "profileCycle"}}, false);
        QVERIFY(primary && primary->custom && primary->normal.value(2).device == DeviceCommand::ProfileCycle);
        QVERIFY(shifted && shifted->custom && shifted->shifted.value(2).device == DeviceCommand::ProfileCycle);
        const QList<Edge> cycle{{2, {}, {}, DeviceCommand::ProfileCycle}};
        Held state;
        QCOMPARE(state.update(2, *primary, true), cycle);
        QVERIFY(state.update(2, *primary, true).isEmpty());
        state.cancel();
        QVERIFY(state.update(2, *shifted, true).isEmpty());
        QVERIFY(state.update(0, *shifted, true).isEmpty());
        QCOMPARE(state.update(3, *shifted, true), cycle);
        QVERIFY(state.update(2, *shifted, true).isEmpty());
        QVERIFY(state.update(0, *shifted, true).isEmpty());
        QCOMPARE(state.update(2, *shifted, true), QList<Edge>({{2, {KEY_F2}}}));
        QCOMPARE(state.update(0, *shifted, true), QList<Edge>({{2, {}}}));
        QVERIFY(state.update(2, *primary, false).isEmpty());
        QVERIFY(state.update(2, *primary, true).isEmpty());
        QVERIFY(state.update(0, *primary, true).isEmpty());
        QCOMPARE(state.update(2, *primary, true), cycle);
    }
    void mouseDefaults()
    {
        using namespace crosspoint::actions;
        const auto map = compile({}, true);
        QVERIFY(map && map->custom);
        Trace trace;
        Dispatcher output(std::make_unique<Recorder>(trace));
        QVERIFY(output.start());
        Held held;
        // Physical 8110 positions differ from the resulting HID usages.
        // Include duplicate reports, a layer change and a released selector.
        auto send = [&](int bits, const Map &bindings) {
            for (const auto &edge : held.update(bits, bindings, true))
                QVERIFY(output.apply("mouse", edge, 0));
        };
        // G9 has no host action until a software binding is selected.
        QCOMPARE(fallback("g9"), "off");
        QVERIFY(held.update(0x100, *map, true).isEmpty());
        QVERIFY(held.update(0, *map, true).isEmpty());
        for (int bit : {4, 8, 32, 64, 128}) {
            send(bit, *map);
            send(bit, *map);
            send(0, *map);
        }
        QCOMPARE(trace.events, QList<int>({BTN_MIDDLE, -BTN_MIDDLE, BTN_SIDE, -BTN_SIDE, BTN_EXTRA, -BTN_EXTRA}));
        QCOMPARE(trace.ticks, QList<Wheel>({Wheel::Left, Wheel::Right}));
        const auto shifted = compile({{"g8", "layer"}, {"layer:g4", "mouse:forward"}}, true);
        QVERIFY(shifted);
        trace.events.clear();
        for (int bits : {512, 520, 8, 0, 8, 0})
            send(bits, *shifted);
        QCOMPARE(trace.events, QList<int>({BTN_EXTRA, -BTN_EXTRA, BTN_SIDE, -BTN_SIDE}));
        const auto raw = rawMouse({{"g8", "layer"}, {"layer:g4", "mouse:forward"}});
        QVERIFY(raw && !raw->custom);
        for (int bits : {512, 520, 8, 0})
            QVERIFY(held.update(bits, *raw, true).isEmpty());
    }
    void profileCycleMouse()
    {
        using namespace crosspoint::actions;
        const auto dpi = rawMouse({{"g6", "cycle"}});
        QVERIFY(dpi && !dpi->custom && dpi->normal.isEmpty());
        const QMap<QString, int> buttons{{"g3", 4}, {"g4", 8}, {"g6", 0x10}, {"g5", 0x20},
            {"tiltLeft", 0x40}, {"tiltRight", 0x80}, {"g9", 0x100}, {"g8", 0x200}, {"g7", 0x400}};
        QCOMPARE(fields(true).size(), 2 * (buttons.size() + 2));
        QVERIFY(!valid("assign:F1", "native"));
        QVERIFY(valid("tiltLeft", "native"));
        QVERIFY(!rawMouse({{"tiltLeft", "off"}})->custom);
        for (auto it = buttons.cbegin(); it != buttons.cend(); ++it) {
            const auto map = compile({{it.key(), "profileCycle"}}, true);
            QVERIFY(map && map->custom);
            Held state;
            QCOMPARE(state.update(it.value(), *map, true), QList<Edge>({{it.value(), {}, {}, DeviceCommand::ProfileCycle}}));
            QVERIFY(state.update(it.value(), *map, true).isEmpty());
            QVERIFY(state.update(0, *map, true).isEmpty());
        }
    }
    void mouseDiscovery()
    {
        using namespace crosspoint::actions;
        const auto map = compile({{"g9", "profileCycle"}, {"g8", "layer"}, {"g4", "mouse:back"},
                                  {"g5", "script"}, {"g3", "launch:" + launchId},
                                  {"layer:g4", "profileCycle"}, {"layer:g9", "key:A"}}, true);
        QVERIFY(map && map->custom);
        Buttons physical;
        Held actions;
        const auto report = [&](int mask, Dispatch mode) {
            physical.update(mask, map->selectors, mode != Dispatch::Blocked);
            return actions.dispatch(physical, *map, mode);
        };
        // Unlock with G9 down. Neither the stale press nor the other
        // actions newly pressed during discovery should play later.
        constexpr int others = 4 | 8 | 0x20 | 0x40;
        QVERIFY(report(0x100, Dispatch::Blocked).isEmpty());
        QVERIFY(report(0x100 | others, Dispatch::DeviceOnly).isEmpty());
        QVERIFY(report(others, Dispatch::DeviceOnly).isEmpty());
        QCOMPARE(report(0x100 | others, Dispatch::DeviceOnly),
                 QList<Edge>({{0x100, {}, {}, DeviceCommand::ProfileCycle}}));
        QVERIFY(report(0x100 | others, Dispatch::All).isEmpty());
        QVERIFY(report(0, Dispatch::All).isEmpty());
        // A shared report still resolves G-Shift before the button.
        QCOMPARE(report(0x200 | 0x100 | 8, Dispatch::DeviceOnly),
                 QList<Edge>({{8, {}, {}, DeviceCommand::ProfileCycle}}));
        QVERIFY(report(0, Dispatch::All).isEmpty());
        QCOMPARE(report(8, Dispatch::All), QList<Edge>({{8, {BTN_SIDE}}}));
        QCOMPARE(report(8, Dispatch::Blocked), QList<Edge>({{8, {}}}));
        QVERIFY(report(8, Dispatch::All).isEmpty());
    }
    void sharedShift()
    {
        using namespace crosspoint::actions;
        QVERIFY(!compile({{"sharedKeyShift", "true"}}, false));
        QVERIFY(!compile({{"sharedButtonShift", 1}}, true));
        const auto idle = compile({{"sharedKeyShift", true}}, false);
        const auto local = compile({{"assign:F1", "layer"}, {"layer:F2", "key:A"}}, false);
        const auto board = compile({{"sharedKeyShift", true}, {"layer:F2", "key:A"}}, false);
        const auto mouse = compile({{"sharedButtonShift", true}, {"g9", "layer"}, {"layer:g8", "key:X"},
                                    {"layer:g9", "script"}, {"g4", "native"}, {"layer:g4", "script"}}, true);
        QVERIFY(idle && !idle->custom && board && board->custom && mouse && local);
        QVERIFY(mouse->scriptControls(true).isEmpty()); // Selector itself and Pass through.
        const auto source = rawMouse({{"g6", "layer"}});
        QVERIFY(source && !source->custom && source->selectors == 0x10);
        const auto script = compile({{"sharedKeyShift", true}, {"layer:F2", "script"}}, false);
        QVERIFY(script && script->scriptControls(false) == QStringList{"layer:F2"});

        ShiftHolders holds;
        Held a, b, c;
        QVERIFY(a.update(1, *local, true).isEmpty());
        QVERIFY(holds.set("one", a.selecting()));
        QVERIFY(!holds.set("one", true));
        QVERIFY(!holds.other("one") && holds.other("two"));
        QCOMPARE(b.update(0x300, *mouse, true, holds.other("two")), QList<Edge>({{0x200, {KEY_X}}}));
        QVERIFY(holds.set("two", b.selecting()));
        QVERIFY(holds.other("one") && holds.other("two"));
        QVERIFY(a.update(0, *local, true, true).isEmpty());
        QVERIFY(holds.set("one", a.selecting()));
        QVERIFY(!holds.other("two") && holds.other("one"));
        QCOMPARE(c.update(2, *board, true, holds.other("three")), QList<Edge>({{2, {KEY_A}}}));
        QVERIFY(!c.selecting()); // A receiver cannot relay a held selector.
        QCOMPARE(a.update(2, *local, true, true), QList<Edge>({{2, {KEY_F2}}}));
        QVERIFY(holds.set("two", false)); // Disconnect while held.
        QVERIFY(!holds.other("three"));
        QVERIFY(c.update(2, *board, true, false).isEmpty());
        QCOMPARE(c.update(0, *board, true), QList<Edge>({{2, {}}}));
        QCOMPARE(c.update(2, *board, true), QList<Edge>({{2, {KEY_F2}}}));
        QVERIFY(c.update(2, *board, true, true).isEmpty());
        QCOMPARE(c.update(0, *board, true, true), QList<Edge>({{2, {}}}));

        holds.set("two", true);
        b.cancel();
        holds.clear();
        QVERIFY(b.update(0x300, *mouse, true).isEmpty());
        QVERIFY(!b.selecting() && !holds.other("one"));
        QVERIFY(b.update(0, *mouse, false).isEmpty());
        QVERIFY(b.update(0x100, *mouse, false).isEmpty());
        QVERIFY(b.update(0x100, *mouse, true).isEmpty());
        QVERIFY(!b.selecting());
        QVERIFY(b.update(0, *mouse, true).isEmpty());
        QVERIFY(b.update(0x100, *mouse, true).isEmpty());
        QVERIFY(b.selecting());

        Held beforeLock;
        QVERIFY(beforeLock.update(1, *local, true).isEmpty() && beforeLock.selecting());
        beforeLock.cancel();
        auto resumed = beforeLock;
        QCOMPARE(resumed.update(3, *local, true), QList<Edge>({{2, {KEY_F2}}}));
        QVERIFY(!resumed.selecting());
        QCOMPARE(resumed.update(0, *local, true), QList<Edge>({{2, {}}}));
        QCOMPARE(resumed.update(3, *local, true), QList<Edge>({{2, {KEY_A}}}));
        QVERIFY(resumed.selecting());
    }

    void interruptedRow()
    {
        using namespace crosspoint::actions;
        const auto map = compile({{"assign:F1", "layer"}, {"assign:F2", "key:A"},
                                  {"layer:F2", "key:B"}, {"assign:F3", "key:X"}}, false);
        QVERIFY(map);
        Held row;
        QCOMPARE(row.update(3, *map, true), QList<Edge>({{2, {KEY_B}}}));
        QVERIFY(row.selecting());
        row.cancel(); // The sink released B when the listener was lost.
        auto retried = row;
        QVERIFY(retried.update(3, *map, true).isEmpty());
        QVERIFY(!retried.selecting());
        QCOMPARE(retried.update(7, *map, true), QList<Edge>({{4, {KEY_X}}}));
        QCOMPARE(retried.update(1, *map, true), QList<Edge>({{4, {}}}));
        QCOMPARE(retried.update(3, *map, true), QList<Edge>({{2, {KEY_A}}}));
        QCOMPARE(retried.update(0, *map, true), QList<Edge>({{2, {}}}));
        QCOMPARE(retried.update(3, *map, true), QList<Edge>({{2, {KEY_B}}}));
        QVERIFY(retried.selecting());
    }

    void rowHandoff()
    {
        using namespace crosspoint::actions;
        const auto first = compile({{"assign:F1", "layer"}, {"layer:F2", "Ctrl+key:B"}}, false);
        const auto second = compile({{"assign:F2", "key:A"}, {"assign:F3", "key:X"}}, false);
        QVERIFY(first && second);
        for (const bool wired : {true, false}) {
            Trace trace;
            Dispatcher sink(std::make_unique<Recorder>(trace));
            QVERIFY(sink.start());
            Held row;
            const auto send = [&](bool cable, int mask, const Map &map) {
                const int address = cable ? 0xff : 2;
                const int feature = cable ? 17 : 14;
                auto packet = QByteArray::fromHex("1100000000").leftJustified(20, 0);
                packet[1] = char(address);
                packet[2] = char(feature);
                packet[4] = char(mask);
                const auto buttons = report(packet, feature, address);
                QCOMPARE(buttons, mask);
                for (const auto &edge : row.update(buttons, map, true))
                    QVERIFY(sink.apply("board", edge, 0));
            };
            send(wired, 3, *first);
            QCOMPARE(trace.events, QList<int>({KEY_LEFTCTRL, KEY_B}));
            QVERIFY(sink.release("board"));
            row.cancel();
            QVERIFY(!row.selecting());
            // A profile changed while offline. Suppress the original chord,
            // but accept a new F3 delivered in the same complete report.
            send(!wired, 7, *second);
            send(!wired, 0, *second);
            send(!wired, 2, *second);
            send(!wired, 0, *second);
            QCOMPARE(trace.events, QList<int>({KEY_LEFTCTRL, KEY_B, -KEY_B, -KEY_LEFTCTRL,
                                                KEY_X, -KEY_X, KEY_A, -KEY_A}));
        }
    }

    void mouseLayers()
    {
        using namespace crosspoint::actions;
        QVERIFY(valid("g9", "layer"));
        QVERIFY(valid("layer:g4", "base"));
        QVERIFY(!valid("layer:g8", "layer"));
        QVERIFY(!valid("layer:tiltRight", "native"));
        QVERIFY(!valid("layer:g1", "key:X"));
        QVERIFY(!valid("layer:layer:g4", "off"));
        QVERIFY(!valid("g5", "base"));
        QVERIFY(!rawMouse({{"layer:g8", "key:A"}})->custom);
        QVERIFY(!rawMouse({{"g9", "layer"}, {"layer:g9", "key:X"}, {"layer:g4", "key:A"},
                           {"layer:g6", "cycle"}})->custom);
        const auto map = compile({{"g9", "layer"}, {"g4", "key:X"}, {"layer:g4", "shift"},
                                  {"layer:g8", "key:A"}, {"g5", "key:B"}, {"tiltLeft", "off"},
                                  {"layer:tiltLeft", "key:C"}}, true);
        QVERIFY(map && map->custom);
        QCOMPARE(map->selectors, 0x100);
        Held held;
        QCOMPARE(held.update(0x308, *map, true), QList<Edge>({{0x200, {KEY_A}}}));
        QVERIFY(held.update(0x208, *map, true).isEmpty());
        QCOMPARE(held.update(0x08, *map, true), QList<Edge>({{0x200, {}}}));
        QVERIFY(held.update(0, *map, true).isEmpty());
        QCOMPARE(held.update(8, *map, true), QList<Edge>({{8, {KEY_X}}}));
        QVERIFY(held.update(0x108, *map, true).isEmpty());
        QCOMPARE(held.update(0x160, *map, true), QList<Edge>({{8, {}}, {0x20, {KEY_B}}, {0x40, {KEY_C}}}));
        QCOMPARE(held.update(0x160, *map, false), QList<Edge>({{0x20, {}}, {0x40, {}}}));
        QVERIFY(held.update(0x160, *map, true).isEmpty());
        QVERIFY(held.update(0x300, *map, true).isEmpty());
    }
    void shortcutValidation()
    {
        using namespace crosspoint::actions;
        const auto action = "launch:" + launchId;
        QCOMPARE(shortcutId(action), launchId);
        QCOMPARE(label(action), QStringLiteral("Launch shortcut"));
        QVERIFY(valid("assign:F1", action));
        QVERIFY(valid("layer:F12", action));
        QVERIFY(!valid("assign:F0", action));
        const QStringList malformed{launchId, "launch:", "launch:00000000-0000-0000-0000-000000000000",
                                    "launch:{" + launchId + "}", "launch:" + launchId.toUpper(),
                                    action + " ", action.chopped(1) + "x", "Ctrl+" + action, action + "+key:A"};
        for (const auto &code : malformed) {
            QVERIFY2(shortcutId(code).isEmpty(), qPrintable(code));
            QVERIFY(!valid("layer:F2", code));
            QVERIFY(!compile({{"g7", code}}, true));
        }
    }
    void shortcutPress()
    {
        using namespace crosspoint::actions;
        const auto action = "launch:" + launchId;
        const auto primary = compile({{"assign:F2", action}}, false);
        const auto shifted = compile({{"assign:F1", "layer"}, {"layer:F2", action}}, false);
        QVERIFY(primary && primary->custom);
        QVERIFY(shifted && shifted->custom);
        const QList<Edge> launch{{2, {}, {}, {}, launchId}};
        Held state;
        QCOMPARE(state.update(2, *primary, true), launch);
        QVERIFY(state.update(2, *primary, true).isEmpty());
        state.cancel();
        QVERIFY(state.update(2, *shifted, true).isEmpty());
        QVERIFY(state.update(0, *shifted, true).isEmpty());
        QCOMPARE(state.update(3, *shifted, true), launch);
        QVERIFY(state.update(2, *shifted, true).isEmpty());
        QVERIFY(state.update(0, *shifted, true).isEmpty());

        const auto mouse = compile({{"g6", action}, {"g7", action}, {"g8", action}}, true);
        QVERIFY(mouse && mouse->custom);
        for (int bit : {0x010, 0x400, 0x200}) {
            QCOMPARE(state.update(bit, *mouse, true), QList<Edge>({{bit, {}, {}, {}, launchId}}));
            QVERIFY(state.update(bit, *mouse, true).isEmpty());
            QVERIFY(state.update(0, *mouse, true).isEmpty());
        }
    }
    void batteryButton()
    {
        using namespace crosspoint::actions;
        QCOMPARE(label("battery"), "Battery level");
        const auto board = compile({{"assign:F1", "layer"}, {"layer:F2", "battery"}}, false);
        const auto mouse = compile({{"tiltLeft", "battery"}}, true);
        QVERIFY(board && board->custom && mouse && mouse->custom);
        Held held;
        QCOMPARE(held.update(3, *board, true), QList<Edge>({{2, {}, {}, DeviceCommand::Battery}}));
        QVERIFY(held.update(3, *board, true).isEmpty());
        QVERIFY(held.update(2, *board, true).isEmpty());
        QVERIFY(held.update(0, *board, true).isEmpty());
        QVERIFY(held.update(0x40, *mouse, false).isEmpty());
        QVERIFY(held.update(0x40, *mouse, true).isEmpty());
        QVERIFY(held.update(0, *mouse, true).isEmpty());
        QCOMPARE(held.update(0x40, *mouse, true), QList<Edge>({{0x40, {}, {}, DeviceCommand::Battery}}));
        const QJsonObject step{{"action", "battery"}, {"hold", 0}, {"pause", 0}};
        QVERIFY(!macro({{"type", "macro"}, {"name", "Battery"}, {"mode", "once"}, {"delay", 0},
                        {"press", QJsonArray{step}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}}));
    }

    void actionCatalog()
    {
        using namespace crosspoint::actions;
        QMap<QString, int> groups;
        for (const auto &record : catalog()) {
            const auto item = record.toMap();
            const auto action = item["action"].toString();
            const auto group = item["group"].toString();
            ++groups[group];
            QVERIFY2(!item["title"].toString().isEmpty(), qPrintable(action));
            QVERIFY2(label(action) != "Unknown action", qPrintable(action));
            for (const auto *field : {"assign:F1", "layer:F7", "g4", "layer:tiltRight"})
                QVERIFY2(valid(field, action), qPrintable(action));
            const auto input = macroInput(action);
            const bool ordinary = group != "System";
            for (const auto *field : {"scrollUp", "layer:scrollDown"})
                QCOMPARE(valid(field, action), ordinary);
            QCOMPARE(input.has_value(), ordinary);
            if (!input) continue;
            const QJsonObject step{{"action", action}, {"hold", input->hold}, {"pause", 50}};
            const auto parsed = macro({{"name", "Test"}, {"type", "macro"}, {"delay", 0}, {"mode", "once"},
                                       {"press", QJsonArray{step}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}});
            QVERIFY2(parsed, qPrintable(action));
            QCOMPARE(parsed->press.size(), input->cost);
            QCOMPARE(input->cost, action == "mouse:double" ? 2 : 1);
            QCOMPARE(input->hold == 0, action.startsWith("wheel:") || action == "mouse:double" || group == "Media");
        }
        QCOMPARE(groups["Shortcuts"], 19);
        QCOMPARE(groups["Plasma"], 7);
        QCOMPARE(groups["System"], 2);
        QCOMPARE(groups["Media"], 8);
        QCOMPARE(groups["Mouse"], 10);
        QVERIFY(groups["Keys"] >= 80);
        for (const auto &slot : fields(true)) {
            const auto choices = quickChoices(slot);
            if (slot.startsWith("layer:")) {
                QVERIFY(choices.isEmpty());
                continue;
            }
            QVERIFY(choices.contains(fallback(slot)));
            QCOMPARE(choices.count("off"), 1);
            QCOMPARE(choices.count("native"), 1);
            for (const auto &choice : choices)
                QVERIFY2(reviewable(slot, choice), qPrintable(slot + "/" + choice));
        }
        QCOMPARE(sensitivityChoices().size(), 6);
        for (const auto &action : sensitivityChoices()) {
            QVERIFY(valid("g8", action) && valid("layer:g7", action));
            QVERIFY(!valid("assign:F8", action) && !valid("scrollUp", action) && !macroInput(action));
        }
        for (const auto *code : {"audio:input", "audio:output", "battery", "profileCycle", "script",
                                 "native", "off", "layer", "base", "Ctrl+key:LCTRL", "Ctrl+mouse:left"})
            QVERIFY2(!macroInput(code), code);
    }

    void doubleClick()
    {
        using namespace crosspoint::actions;
        const auto action = QStringLiteral("mouse:double");
        QCOMPARE(label(action), "Double-click");
        QVERIFY(!valid("assign:F2", "Ctrl+" + action));
        QVERIFY(!valid("assign:F2", "goToShift"));
        const auto dpi = rawMouse({{"g6", "layer"}, {"g7", "goToShift"}, {"layer:g8", "goToShift"}});
        QVERIFY(dpi && !dpi->custom);
        const auto board = compile({{"assign:F1", "layer"}, {"layer:F2", action}}, false);
        const auto mouse = compile({{"g6", action}}, true);
        QVERIFY(board && mouse && board->custom && mouse->custom);
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        QCOMPARE(t.buttons.count(BTN_LEFT), 1);
        Held held;
        const auto report = [&](int mask, qint64 now) {
            for (const auto &edge : held.update(mask, *board, true))
                QVERIFY(out.apply("board", edge, now));
        };
        report(3, 0);
        report(2, 1);
        report(0, 5);
        QVERIFY(out.advance(24));
        QCOMPARE(t.events, QList<int>({BTN_LEFT, -BTN_LEFT}));
        QVERIFY(out.advance(25));
        QCOMPARE(t.events, QList<int>({BTN_LEFT, -BTN_LEFT, BTN_LEFT, -BTN_LEFT}));
        t.events.clear();
        for (const auto &edge : held.update(0x10, *mouse, true))
            QVERIFY(out.apply("mouse", edge, 100));
        QVERIFY(held.update(0x10, *mouse, true).isEmpty());
        QVERIFY(out.release("mouse"));
        QVERIFY(out.advance(200));
        QCOMPARE(t.events, QList<int>({BTN_LEFT, -BTN_LEFT}));

        const QJsonObject row{{"action", action}, {"hold", 0}, {"pause", 90}};
        QJsonObject data{{"type", "macro"}, {"name", "Clicks"}, {"mode", "once"}, {"delay", 0},
                         {"press", QJsonArray{row}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
        const auto custom = macro(data);
        QVERIFY(custom);
        QCOMPARE(custom->press, QList<Step>({{{BTN_LEFT}, 0, 25}, {{BTN_LEFT}, 0, 90}}));
        data["delay"] = 500;
        const auto fixed = macro(data);
        QVERIFY(fixed);
        QCOMPARE(fixed->press, QList<Step>({{{BTN_LEFT}, 0, 25}, {{BTN_LEFT}, 0, 0}}));
        for (const auto &key : {"hold", "ticks", "edge"}) {
            auto invalid = row;
            invalid[key] = key == QStringLiteral("edge") ? QJsonValue("down") : QJsonValue(1);
            data["press"] = QJsonArray{invalid};
            QVERIFY(!macro(data));
        }
        QJsonArray many;
        for (int i = 0; i < 64; ++i)
            many.append(row);
        data["press"] = many;
        QVERIFY(macro(data));
        many.append(row);
        data["press"] = many;
        QVERIFY(!macro(data));
    }

    void wheelDirections()
    {
        using namespace crosspoint::actions;
        for (const auto &name : QStringList{"scrollUp", "scrollDown"}) {
            const auto shifted = "layer:" + name;
            QCOMPARE(fallback(name), "native");
            QCOMPARE(fallback(shifted), "base");
            QVERIFY(!valid(name, "base") && !valid(shifted, "native"));
            for (const auto &bad : {"shift", "up", "layer", "profileCycle", "script", "audio:output", "battery"}) {
                QVERIFY(!valid(name, bad) && !valid(shifted, bad));
                QVERIFY(!compile({{name, bad}}, true));
            }
            QVERIFY(!valid(shifted, QVariantMap{{"type", "macro"}}));
            QVERIFY(!compile({{shifted, "media:play"}}, true)->usesWheelInputs());
        }
        const auto shifted = rawMouse({{"g9", "layer"}, {"layer:scrollUp", "media:louder"},
                                       {"layer:scrollDown", "off"}});
        QVERIFY(shifted && shifted->custom && shifted->usesWheelInputs());
        QCOMPARE(shifted->selectors, 0x100);
        QVERIFY(shifted->shifted.isEmpty() && shifted->normal.size() == 1);
        const auto shared = rawMouse({{"sharedButtonShift", true}, {"layer:scrollUp", "wheel:right"},
                                      {"scrollDown", "Ctrl+key:C"}});
        QVERIFY(shared && shared->usesWheelInputs() && shared->normal.isEmpty());
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(!out.turn("mouse", *shifted, 1, false));
        QVERIFY(out.start());
        QVERIFY(out.turn("mouse", *shifted, 2, false));
        QVERIFY(out.turn("mouse", *shifted, -1, false));
        QVERIFY(out.turn("mouse", *shifted, 2, true));
        QVERIFY(out.turn("mouse", *shifted, -2, true));
        QCOMPARE(t.events, QList<int>({KEY_VOLUMEUP, -KEY_VOLUMEUP, KEY_VOLUMEUP, -KEY_VOLUMEUP}));
        t.events.clear();
        QVERIFY(out.turn("mouse", *shared, 1, true));
        QCOMPARE(t.ticks, QList<Wheel>({Wheel::Up, Wheel::Up, Wheel::Down, Wheel::Right}));
        QVERIFY(out.set("keyboard", 1, {KEY_LEFTCTRL}));
        QVERIFY(out.turn("mouse", *shared, -2, true));
        QVERIFY(out.set("keyboard", 1, {}));
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_C, -KEY_C, KEY_C, -KEY_C, -KEY_LEFTCTRL}));
        t.events.clear();
        const auto clicks = compile({{"scrollUp", "mouse:double"}, {"scrollDown", "off"}}, true);
        QVERIFY(clicks && out.turn("mouse", *clicks, 1, false));
        QVERIFY(out.turn("mouse", *clicks, -1, false));
        QCOMPARE(t.events, QList<int>({BTN_LEFT, -BTN_LEFT, BTN_LEFT, -BTN_LEFT}));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(!out.turn("mouse", *shared, 33, true));
        t.failScrollAt = t.ticks.size() + 1;
        QVERIFY(!out.turn("mouse", *shared, 1, true));
        QVERIFY(!out.turn("mouse", *shifted, 1, true));
    }
    void wheelAssignments()
    {
        using namespace crosspoint::actions;
        const QMap<QString, Wheel> directions{{"up", Wheel::Up}, {"down", Wheel::Down},
                                              {"left", Wheel::Left}, {"right", Wheel::Right}};
        const auto items = catalog();
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        QVERIFY(!t.keys.contains(KEY_RESERVED) && !t.buttons.contains(KEY_RESERVED));
        for (auto it = directions.cbegin(); it != directions.cend(); ++it) {
            const auto action = "wheel:" + it.key();
            const auto title = "Scroll " + it.key();
            QCOMPARE(label(action), title);
            QVERIFY(items.contains(QVariantMap{{"action", action}, {"title", title}, {"group", "Mouse"}}));
            QVERIFY(!valid("assign:F2", "Ctrl+" + action));
            QVERIFY(!compile({{"g7", "Shift+" + action}}, true));
            const auto mouse = compile({{"g6", action}}, true);
            QVERIFY(mouse && mouse->custom && mouse->normal.value(0x010).wheel == it.value());
            Held held;
            const auto down = held.update(0x010, *mouse, true);
            QCOMPARE(down, QList<Edge>({{0x010, {}, {}, {}, {}, it.value()}}));
            QVERIFY(out.apply("mouse", down.first(), 0));
            QVERIFY(held.update(0x010, *mouse, true).isEmpty());
            const auto up = held.update(0, *mouse, true);
            QCOMPARE(up, QList<Edge>({{0x010, {}}}));
            QVERIFY(out.apply("mouse", up.first(), 5));
            QCOMPARE(t.ticks, QList<Wheel>({it.value()}));
            QCOMPARE(out.deadline(), -1);
            t.ticks.clear();
        }
        QVERIFY(t.events.isEmpty());
        QVERIFY(!valid("g6", "wheel:"));
        QVERIFY(!compile({{"assign:F1", "wheel:diagonal"}}, false));
    }
    void wheelLayerRepeat()
    {
        using namespace crosspoint::actions;
        const auto board = compile({{"assign:F1", "layer"}, {"assign:F2", "wheel:up"},
                                    {"layer:F2", "wheel:left"}}, false);
        QVERIFY(board && board->custom);
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        Held held;
        const auto report = [&](int mask, qint64 now) {
            for (const auto &edge : held.update(mask, *board, true))
                QVERIFY(out.apply("board", edge, now));
        };
        report(3, 10);
        report(3, 50);
        report(2, 75); // Lifting G-Shift keeps the original direction until F2 comes up.
        QVERIFY(!out.playing("board"));
        QCOMPARE(out.deadline(), 110);
        QVERIFY(out.advance(109));
        QCOMPARE(t.ticks, QList<Wheel>({Wheel::Left}));
        QVERIFY(out.advance(110));
        QCOMPARE(out.deadline(), 210);
        QVERIFY(out.advance(900));
        QVERIFY(out.advance(900));
        QCOMPARE(t.ticks, QList<Wheel>({Wheel::Left, Wheel::Left, Wheel::Left}));
        QCOMPARE(out.deadline(), 1000);
        report(0, 999);
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.advance(1200));
        report(2, 1210);
        QCOMPARE(t.ticks.size(), 4);
        QCOMPARE(t.ticks.last(), Wheel::Up);
        report(0, 1220);
        QVERIFY(t.events.isEmpty());
    }
    void wheelCancellation()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge down{1, {}, {}, {}, {}, Wheel::Down};
        const Edge right{1, {}, {}, {}, {}, Wheel::Right};
        const Edge run{2, {}, Macro{Mode::Repeat, {{{KEY_A}, 50, 10}}}};
        QVERIFY(out.apply("board", down, 0));
        QVERIFY(out.apply("board", run, 1));
        QVERIFY(out.playing("board"));
        QVERIFY(out.apply("mouse", right, 10));
        QVERIFY(out.cancelMacros("board"));
        QVERIFY(!out.playing("board"));
        QCOMPARE(out.deadline(), 100);
        QVERIFY(out.advance(100));
        QVERIFY(out.release("board"));
        QCOMPARE(out.deadline(), 110);
        QVERIFY(out.advance(110));
        QVERIFY(out.apply("mouse", down, 120));
        QCOMPARE(out.deadline(), 220);
        QVERIFY(out.apply("mouse", {1, {BTN_LEFT}}, 150));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.advance(500));
        QCOMPARE(t.ticks, QList<Wheel>({Wheel::Down, Wheel::Right, Wheel::Down, Wheel::Right, Wheel::Down}));
        QVERIFY(out.apply("mouse", right, 510));
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A, BTN_LEFT, -BTN_LEFT}));
        out.stop();
        QCOMPARE(out.deadline(), -1);
    }
    void longMacroTiming()
    {
        using namespace crosspoint::actions;
        QJsonObject row{{"action", "key:A"}, {"hold", maxMacroTime}, {"pause", maxMacroTime}};
        QJsonObject data{{"type", "macro"}, {"name", "Timer"}, {"mode", "once"}, {"delay", 0},
                         {"press", QJsonArray{row, row}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
        const auto parsed = macro(data);
        QVERIFY(parsed);
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        constexpr qint64 start = 4'000'000'000;
        QVERIFY(out.apply("board", {1, {}, parsed}, start));
        QCOMPARE(out.deadline(), start + maxMacroTime);
        QVERIFY(out.advance(start + maxMacroTime));
        QCOMPARE(out.deadline(), start + 2 * maxMacroTime);
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A}));
        QVERIFY(out.advance(out.deadline()));
        QVERIFY(out.release("board"));
        QCOMPARE(out.deadline(), -1);
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A, KEY_A, -KEY_A}));
        data["delay"] = maxMacroTime;
        QVERIFY(macro(data));
        data["delay"] = maxMacroTime + 1;
        QVERIFY(!macro(data));
        data["delay"] = 0;
        for (const auto &field : {"pause", "hold"}) {
            auto invalid = row;
            invalid[field] = maxMacroTime + 1;
            data["press"] = QJsonArray{invalid};
            QVERIFY(!macro(data));
        }
    }
    void wheelMacro()
    {
        using namespace crosspoint::actions;
        const auto row = [](const QString &action, int hold, int pause) {
            return QJsonObject{{"action", action}, {"hold", hold}, {"pause", pause}};
        };
        QJsonObject data{{"type", "macro"}, {"name", "Scroll"}, {"mode", "once"}, {"delay", 0},
                         {"press", QJsonArray{row("wheel:up", 0, 125), row("wheel:right", 0, 0)}},
                         {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
        const auto parsed = macro(data);
        QVERIFY(parsed);
        QCOMPARE(parsed->press, QList<Step>({{{}, 0, 125, Wheel::Up}, {{}, 0, 0, Wheel::Right}}));
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        QVERIFY(out.apply("board", {1, {}, parsed}, 0));
        QVERIFY(out.playing("board"));
        QCOMPARE(out.deadline(), 125);
        QVERIFY(out.advance(100));
        QCOMPARE(t.ticks, QList<Wheel>({Wheel::Up}));
        QVERIFY(out.advance(125));
        QVERIFY(out.advance(500));
        QCOMPARE(t.ticks, QList<Wheel>({Wheel::Up, Wheel::Right}));
        QVERIFY(t.events.isEmpty());
        QVERIFY(!out.playing("board"));
        QCOMPARE(out.deadline(), -1);
        data["delay"] = 50;
        const auto fixed = macro(data);
        QVERIFY(fixed);
        QCOMPARE(fixed->press, QList<Step>({{{}, 0, 50, Wheel::Up}, {{}, 0, 0, Wheel::Right}}));
        data["press"] = QJsonArray{row("wheel:down", 1, 0)};
        QVERIFY(!macro(data));
        data["delay"] = 0;
        QVERIFY(!macro(data));
        data["press"] = QJsonArray{row("Ctrl+wheel:left", 0, 0)};
        QVERIFY(!macro(data));
    }
    void wheelGroups()
    {
        using namespace crosspoint::actions;
        QJsonObject row{{"action", "wheel:left"}, {"hold", 0}, {"pause", 220}, {"ticks", 3}};
        QJsonObject data{{"type", "macro"}, {"name", "Scroll"}, {"mode", "once"}, {"delay", 0},
                         {"press", QJsonArray{row}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
        const auto custom = macro(data);
        QVERIFY(custom);
        QCOMPARE(custom->press, QList<Step>({{{}, 0, 25, Wheel::Left}, {{}, 0, 25, Wheel::Left},
                                             {{}, 0, 220, Wheel::Left}}));
        data["delay"] = 80;
        const auto fixed = macro(data);
        QVERIFY(fixed);
        QCOMPARE(fixed->press, QList<Step>({{{}, 0, 80, Wheel::Left}, {{}, 0, 80, Wheel::Left},
                                            {{}, 0, 0, Wheel::Left}}));
        for (const auto &count : QJsonArray{0, -1, 1.25, 129, 2147483647, "2", true}) {
            row["ticks"] = count;
            data["press"] = QJsonArray{row};
            QVERIFY(!macro(data));
        }
        row["ticks"] = 128;
        data["press"] = QJsonArray{row};
        QVERIFY(macro(data));
        data["mode"] = "sequence";
        data["release"] = QJsonArray{row};
        QVERIFY(!macro(data));
        data["release"] = QJsonArray{};
        for (const auto &action : {"media:mute", "key:A", "wait"}) {
            row["action"] = action;
            row["hold"] = action == QStringLiteral("media:mute") ? 0 : 100;
            row["pause"] = 0;
            data["delay"] = 0;
            data["press"] = QJsonArray{row};
            QVERIFY(!macro(data));
        }
    }
    void audioBindings()
    {
        using namespace crosspoint::actions;
        const auto board = compile({{"assign:F1", "layer"}, {"assign:F2", "audio:output"},
                                    {"layer:F2", "audio:input"}}, false);
        const auto mouse = compile({{"g8", "audio:input"}}, true);
        QVERIFY(board && board->custom && mouse && mouse->custom);
        Held keys, buttons;
        const Edge output{2, {}, {}, {}, {}, Wheel::None, Audio::Output};
        const Edge input{2, {}, {}, {}, {}, Wheel::None, Audio::Input};
        QCOMPARE(keys.update(2, *board, true), QList<Edge>{output});
        QVERIFY(keys.update(2, *board, true).isEmpty());
        QVERIFY(keys.update(0, *board, true).isEmpty());
        QCOMPARE(keys.update(3, *board, true), QList<Edge>{input});
        QVERIFY(keys.update(2, *board, true).isEmpty());
        QVERIFY(keys.update(0, *board, true).isEmpty());
        QVERIFY(buttons.update(0x200, *mouse, false).isEmpty());
        QVERIFY(buttons.update(0x200, *mouse, true).isEmpty());
        QVERIFY(buttons.update(0, *mouse, true).isEmpty());
        QCOMPARE(buttons.update(0x200, *mouse, true),
                 QList<Edge>({{0x200, {}, {}, {}, {}, Wheel::None, Audio::Input}}));
        QVERIFY(buttons.update(0, *mouse, true).isEmpty());
        QVERIFY(!valid("g7", "audio:unknown"));
        QVERIFY(!valid("assign:F3", "Ctrl+audio:output"));
        for (const auto hold : {0, 50}) {
            const QJsonObject step{{"action", "audio:output"}, {"hold", hold}, {"pause", 0}};
            QVERIFY(!macro({{"type", "macro"}, {"name", "Audio"}, {"mode", "once"}, {"delay", 0},
                            {"press", QJsonArray{step}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}}));
        }
    }
    void mousePlaybackTakeover()
    {
        using namespace crosspoint::actions;
        const QJsonObject tick{{"action", "wheel:up"}, {"hold", 0}, {"pause", 25}};
        const QJsonObject macro{{"type", "macro"}, {"name", "Scroll"}, {"mode", "toggle"}, {"delay", 0},
                                {"press", QJsonArray{tick}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
        for (const QString action : {"shift", "up", "down", "cycle", "default", "goToShift", "script"}) {
            for (bool shifted : {false, true}) {
                QVariantMap table{{"g9", "layer"}};
                table[shifted ? "g4" : "layer:g4"] = macro.toVariantMap();
                table[shifted ? "layer:g4" : "g4"] = action;
                const auto map = compile(table, true);
                QVERIFY(map && map->custom);
                Trace t;
                Dispatcher out(std::make_unique<Recorder>(t));
                QVERIFY(out.start());
                QVERIFY(out.apply("mouse", {0x20, {KEY_B}}, 0));
                Held held;
                QList<int> script;
                const auto send = [&](int mask, int now) {
                    for (const auto &edge : held.update(mask, *map, true)) {
                        if (edge.script) {
                            QVERIFY(!out.playing("mouse"));
                            script.append(edge.script);
                        } else {
                            QVERIFY(out.apply("mouse", edge, now));
                        }
                    }
                };
                send(shifted ? 8 : 0x108, 1);
                send(0, 2);
                QVERIFY(out.playing("mouse"));
                send(shifted ? 0x108 : 8, 3);
                QVERIFY(!out.playing("mouse"));
                send(8, 4); // Lifting G-Shift cannot restart the original action.
                send(0, 5);
                QVERIFY(out.advance(200));
                QCOMPARE(out.deadline(), -1);
                QCOMPARE(t.ticks, QList<Wheel>{Wheel::Up});
                QCOMPARE(t.events, QList<int>{KEY_B});
                QCOMPARE(script, action == "script" ? QList<int>({1, -1}) : QList<int>{});
                QVERIFY(out.release("mouse"));
            }
        }
        // G8 defaults to DPI up. A toggle on the other layer can survive
        // lift, so G8 must issue the same replacement as a device command.
        const auto map = compile({{"g9", "layer"}, {"layer:g8", macro.toVariantMap()}}, true);
        QVERIFY(map && map->custom);
        Held held;
        QVERIFY(held.update(0x300, *map, true).value(0).macro.has_value());
        held.update(0, *map, true);
        QCOMPARE(held.update(0x200, *map, true), QList<Edge>({{0x200, {}, {}, DeviceCommand::CancelPlayback}}));
        QVERIFY(held.update(0, *map, true).isEmpty());
    }
    void shiftedCommands()
    {
        using namespace crosspoint::actions;
        const QJsonObject tick{{"action", "wheel:up"}, {"hold", 0}, {"pause", 25}};
        const QJsonObject macro{{"type", "macro"}, {"name", "Scroll"}, {"mode", "toggle"}, {"delay", 0},
                                {"press", QJsonArray{tick}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
        for (const auto &action : QStringList{"audio:input", "audio:output", "launch:" + launchId, "profileCycle"}) {
            const auto map = compile({{"assign:F1", "layer"}, {"assign:F2", macro.toVariantMap()},
                                      {"layer:F2", action}}, false);
            QVERIFY(map && map->custom);
            Held held;
            Trace t;
            Dispatcher out(std::make_unique<Recorder>(t));
            QVERIFY(out.start());
            QVERIFY(out.apply("board", {4, {KEY_B}}, 0));
            const auto send = [&](int mask, int now) {
                for (const auto &edge : held.update(mask, *map, true))
                    QVERIFY(out.apply("board", edge, now));
            };
            send(2, 1);
            send(0, 2);
            QVERIFY(out.playing("board"));
            send(3, 3);
            send(0, 4);
            QVERIFY(!out.playing("board"));
            QVERIFY(out.advance(200));
            QCOMPARE(out.deadline(), -1);
            QCOMPARE(t.ticks, QList<Wheel>{Wheel::Up});
            QCOMPARE(t.events, QList<int>{KEY_B});
            QVERIFY(out.release("board"));
            QCOMPARE(t.events, QList<int>({KEY_B, -KEY_B}));
        }
        for (const auto &action : QStringList{"audio:output", "launch:" + launchId, "profileCycle", "wheel:up"}) {
            const auto map = compile({{"layer:F2", action}}, false);
            QVERIFY(map && !map->custom && map->shifted.contains(2));
        }
        QVERIFY(!rawMouse({{"g7", "off"}})->custom);
    }
    void wheelWriteFailure()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        const Edge down{1, {}, {}, {}, {}, Wheel::Down};
        QVERIFY(!out.apply("mouse", down, 0));
        QVERIFY(t.ticks.isEmpty());
        QVERIFY(out.start());
        QVERIFY(out.apply("board", {1, {}, Macro{Mode::Repeat, {{{KEY_LEFTCTRL, KEY_A}, 150, 0}}}}, 0));
        t.failScrollAt = 2;
        QVERIFY(out.apply("mouse", down, 0));
        QVERIFY(!out.advance(100));
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A, -KEY_A, -KEY_LEFTCTRL}));
        QVERIFY(!out.error().isEmpty());
        QVERIFY(!out.playing("board"));
        QCOMPARE(t.closes, 1);
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.start());
        t.failScrollAt = 3;
        const Edge macroTick{1, {}, Macro{Mode::Once, {{{}, 0, 50, Wheel::Up}}}};
        QVERIFY(!out.apply("board", macroTick, 200));
        QVERIFY(!out.playing("board"));
        QCOMPARE(t.closes, 2);
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.start());
        t.failScrollAt = 4;
        QVERIFY(!out.apply("mouse", down, 300));
        QCOMPARE(t.closes, 3);
        QCOMPARE(out.deadline(), -1);
        QCOMPARE(t.ticks, QList<Wheel>({Wheel::Down, Wheel::Down, Wheel::Up, Wheel::Down}));
    }
    void explicitStart()
    {
        Trace t;
        Dispatcher output(std::make_unique<Recorder>(t));
        QVERIFY(!output.set("board", 0, {KEY_A}));
        QCOMPARE(t.opens, 0);
        t.unavailable = true;
        QVERIFY(!output.start());
        QCOMPARE(output.error(), QStringLiteral("Unavailable"));
        QCOMPARE(t.closes, 1);
        t.unavailable = false;
        QVERIFY(output.start());
        QVERIFY(output.start());
        QCOMPARE(t.opens, 2);
        QVERIFY(output.error().isEmpty());
        // udev's ID_INPUT_KEYBOARD check requires key bits 1 through 31.
        for (int code = 1; code <= 31; ++code)
            QVERIFY(t.keys.contains(code));
        QVERIFY(t.keys.contains(KEY_PLAYPAUSE));
        QVERIFY(!t.keys.contains(BTN_LEFT));
        QVERIFY(t.buttons.contains(BTN_LEFT));
        QVERIFY(!t.buttons.contains(KEY_A));
        QVERIFY(t.events.isEmpty());
        output.stop();
        output.stop();
        QCOMPARE(t.closes, 2);
    }

    void macroLaunchParsing()
    {
        using namespace crosspoint::actions;
        QJsonObject row{{"action", "launch:" + launchId}, {"hold", 0}, {"pause", 35}};
        QJsonObject data{{"type", "macro"}, {"name", "Open"}, {"mode", "once"}, {"delay", 0},
                         {"press", QJsonArray{row}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
        const auto parsed = macro(data);
        QVERIFY(parsed && !usesText(*parsed));
        QVERIFY(usesLaunch(*parsed));
        const auto assignment = data.toVariantMap();
        const auto mouse = compile({{"g6", assignment}}, true);
        const auto hidden = compile({{"layer:F2", assignment}}, false);
        const auto shared = compile({{"sharedKeyShift", true}, {"layer:F2", assignment}}, false);
        const auto direct = compile({{"assign:F2", "launch:" + launchId}}, false);
        QVERIFY(mouse && mouse->hasLaunch() && hidden && !hidden->hasLaunch());
        QVERIFY(shared && shared->hasLaunch() && direct && direct->hasLaunch());
        QCOMPARE(parsed->press, QList<Step>{launchStep(launchId, 35)});
        const QJsonObject rejected{{"hold", 1}, {"edge", "down"}, {"ticks", 1}, {"text", "x"},
                                   {"file", "path"}, {"action", "launch:" + launchId.toUpper()}};
        for (auto it = rejected.begin(); it != rejected.end(); ++it) {
            auto invalid = row;
            invalid[it.key()] = it.value();
            data["press"] = QJsonArray{invalid};
            QVERIFY(!macro(data));
        }
        for (const auto &flag : QJsonArray{false, 1, "true"}) {
            row["repeatLaunch"] = flag;
            data["press"] = QJsonArray{row};
            QVERIFY(!macro(data));
        }
        row["repeatLaunch"] = true;
        data["delay"] = 80;
        data["press"] = QJsonArray{row, row};
        const auto fixed = macro(data);
        QVERIFY(fixed);
        QCOMPARE(fixed->press, QList<Step>({launchStep(launchId, 80, true), launchStep(launchId, 0, true)}));
        row["action"] = "media:play";
        data["press"] = QJsonArray{row};
        QVERIFY(!macro(data));
        QVERIFY(!validEdges({Mode::Once, {down(BTN_LEFT, 5), launchStep(launchId), up(BTN_LEFT)}}));
        QVERIFY(!validEdges({Mode::Once, {launchStep("launch:" + launchId)}}));
        auto mixed = launchStep(launchId);
        mixed.text = "x";
        QVERIFY(!validEdges({Mode::Once, {mixed}}));
    }

    void macroLaunchOrder()
    {
        using namespace crosspoint::actions;
        Trace t;
        LaunchLog log;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge trigger{1, {}, Macro{Mode::Sequence, {{{KEY_A}, 10, 5}, launchStep(launchId, 10)},
            {launchStep(secondId, 25)}, {launchStep(launchId)}}};
        QVERIFY(!out.apply("board", trigger, 0));
        QVERIFY(!out.error().isEmpty() && t.events.isEmpty());
        log.attach(out);
        QVERIFY(out.apply("board", trigger, 0));
        QCOMPARE(log.checks.size(), 1);
        QCOMPARE(log.checks.first(), QStringList({launchId, secondId}));
        QCOMPARE(t.events, QList<int>{KEY_A});
        QVERIFY(out.advance(10));
        QVERIFY(log.attempts.isEmpty());
        QVERIFY(out.advance(15));
        QCOMPARE(log.attempts, QStringList{launchId});
        QCOMPARE(out.deadline(), 25);
        QVERIFY(out.advance(25));
        QVERIFY(out.advance(50));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.playing("board"));
        QVERIFY(out.apply("board", {1, {}}, 60));
        QCOMPARE(log.attempts, QStringList({launchId, secondId, launchId}));
        QCOMPARE(log.sources, QStringList({"board", "board", "board", "board"}));
        QVERIFY(!out.playing("board"));
        QVERIFY(out.apply("board", trigger, 80));
        QVERIFY(out.cancelMacros("board"));
        QVERIFY(out.advance(250));
        QCOMPARE(log.checks.size(), 2);
        QCOMPARE(log.attempts.size(), 3);
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A, KEY_A, -KEY_A}));
    }

    void macroLaunchStaleCheck()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        QList<quint64> pending, cancelled;
        out.setExternalOutput([&](const QString &, const QStringList &ids, quint64 check, qint64) {
            QCOMPARE(ids, QStringList{launchId});
            pending.append(check);
        }, [&](quint64 ticket) { cancelled.append(ticket); });
        const Edge trigger{2, {}, Macro{Mode::Once, {{{KEY_A}, 5, 5}, launchStep(launchId)}}};
        const Dispatcher::Launch ready{[](const QString &, quint64, qint64) { return true; }};
        QVERIFY(out.apply("board", trigger, 1));
        QCOMPARE(pending.size(), 1);
        const auto old = pending.last();
        QVERIFY(out.apply("mouse", trigger, 2));
        QCOMPARE(pending.size(), 2);
        const auto mouse = pending.last();
        QVERIFY(out.apply("mouse", {2, {}, {}, DeviceCommand::CancelPlayback}, 3));
        QVERIFY(out.awaitingCheck(old) && !out.awaitingCheck(mouse));
        QVERIFY(out.release("board")); // Profile switch or disconnect.
        QVERIFY(out.apply("board", trigger, 4));
        QCOMPARE(pending.size(), 3);
        const auto current = pending.last();
        QVERIFY(out.finishCheck(old, ready, 5) && out.finishCheck(mouse, ready, 6));
        QVERIFY(out.awaitingCheck(current) && t.events.isEmpty());
        QVERIFY(out.cancelLaunches());
        QCOMPARE(cancelled, QList<quint64>({mouse, old, current}));
        QVERIFY(out.finishCheck(current, ready, 7));
        QVERIFY(!out.playing("board") && !out.playing("mouse") && t.events.isEmpty());
        QVERIFY(out.apply("board", trigger, 8));
        QCOMPARE(pending.size(), 4);
        QVERIFY(out.finishCheck(pending.last(), {}, 9));
        QVERIFY(!out.playing("board") && t.events.isEmpty());
    }

    void macroLaunchDeferred()
    {
        using namespace crosspoint::actions;
        Trace t;
        LaunchLog log;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        log.attach(out);
        log.defer = true;
        const Edge trigger{1, {}, Macro{Mode::Repeat, {launchStep(launchId, 25, true), {{KEY_A}, 5, 0}}}};
        QVERIFY(out.apply("board", trigger, 0));
        const auto first = log.tickets.last();
        QVERIFY(out.awaitingLaunch(first));
        QVERIFY(out.release("board"));
        QCOMPARE(log.cancelled, QList<quint64>{first});
        QVERIFY(out.apply("board", trigger, 10));
        const auto second = log.tickets.last();
        out.finishLaunch(first, true, 11); // Reconnect used the same device and slot.
        QVERIFY(out.advance(100));
        QVERIFY(out.awaitingLaunch(second) && t.events.isEmpty());
        out.finishLaunch(second, false, 110);
        QVERIFY(!out.playing("board") && t.events.isEmpty());
        QVERIFY(out.apply("board", trigger, 200));
        out.finishLaunch(log.tickets.last(), true, 800);
        QCOMPARE(out.deadline(), 825);
        QVERIFY(out.advance(825));
        QVERIFY(out.advance(830));
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A}));
        QCOMPARE(out.deadline(), 1800); // Cooldown starts with confirmed dispatch.
        QVERIFY(out.advance(1800));
        QVERIFY(out.awaitingLaunch(log.tickets.last()));
        QVERIFY(out.cancelMacros("board"));
        QCOMPARE(log.cancelled.last(), log.tickets.last());
        out.finishLaunch(log.tickets.last(), true, 1801);
        QVERIFY(out.advance(3000));
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A}));
        QVERIFY(!out.playing("board") && out.deadline() == -1);
    }

    void macroLaunchOncePerActivation()
    {
        using namespace crosspoint::actions;
        for (auto mode : {Mode::Repeat, Mode::Toggle}) {
            Trace t;
            LaunchLog log;
            Dispatcher out(std::make_unique<Recorder>(t));
            QVERIFY(out.start());
            log.attach(out);
            const Edge only{1, {}, Macro{mode, {launchStep(launchId, 25)}}};
            QVERIFY(out.apply("board", only, 0));
            if (mode == Mode::Toggle)
                QVERIFY(out.apply("board", {1, {}}, 1));
            QVERIFY(out.advance(25));
            QCOMPARE(out.deadline(), -1);
            QVERIFY(out.playing("board"));
            QVERIFY(out.advance(5000));
            QVERIFY(out.apply("board", mode == Mode::Toggle ? only : Edge{1, {}}, 5010));
            QVERIFY(!out.playing("board"));
            QCOMPARE(log.attempts, QStringList{launchId});
            const Edge mixed{1, {}, Macro{mode, {launchStep(launchId, 5), {{KEY_B}, 15, 5}}}};
            QVERIFY(out.apply("board", mixed, 5100));
            for (int now : {5105, 5120, 5125, 5130})
                QVERIFY(out.advance(now));
            QVERIFY(out.apply("board", mode == Mode::Toggle ? mixed : Edge{1, {}}, 5131));
            QVERIFY(out.advance(5145));
            QVERIFY(out.advance(5150));
            QCOMPARE(t.events, QList<int>({KEY_B, -KEY_B, KEY_B, -KEY_B}));
            QCOMPARE(log.attempts, QStringList({launchId, launchId}));
            QCOMPARE(log.checks.size(), 2);
            QVERIFY(!out.playing("board"));
        }
    }

    void macroLaunchCooldown()
    {
        using namespace crosspoint::actions;
        for (auto mode : {Mode::Repeat, Mode::Toggle, Mode::Sequence}) {
            Trace t;
            LaunchLog log;
            Dispatcher out(std::make_unique<Recorder>(t));
            QVERIFY(out.start());
            log.attach(out);
            const QList<Step> loop{launchStep(launchId, 10, true), {{KEY_B}, 10, 5}};
            const Edge trigger{1, {}, mode == Mode::Sequence ? Macro{mode, {}, loop, {launchStep(secondId)}}
                                                            : Macro{mode, loop}};
            QVERIFY(out.apply("mouse", trigger, 0));
            for (int now : {10, 20, 25, 999})
                QVERIFY(out.advance(now));
            QCOMPARE(out.deadline(), 1000);
            QCOMPARE(log.attempts, QStringList{launchId});
            QVERIFY(out.advance(2400)); // Late wake starts one pass with a fresh second.
            for (int now : {2400, 2410, 2420, 2425})
                QVERIFY(out.advance(now));
            QCOMPARE(out.deadline(), 3400);
            QCOMPARE(log.attempts, QStringList({launchId, launchId}));
            QVERIFY(out.apply("mouse", mode == Mode::Toggle ? trigger : Edge{1, {}}, 2500));
            QVERIFY(!out.playing("mouse"));
            QVERIFY(out.advance(5000));
            QCOMPARE(out.deadline(), -1);
            QCOMPARE(log.checks.size(), 1);
            QCOMPARE(log.attempts.size(), mode == Mode::Sequence ? 3 : 2);
            if (mode == Mode::Sequence)
                QCOMPARE(log.attempts.last(), secondId);
            QCOMPARE(t.events, QList<int>({KEY_B, -KEY_B, KEY_B, -KEY_B}));
        }
    }

    void macroLaunchLiftDuringPrefix()
    {
        using namespace crosspoint::actions;
        Trace t;
        LaunchLog log;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        log.attach(out);
        const QList<Step> loop{{{KEY_A}, 5, 5}, launchStep(launchId, 5, true), {{KEY_B}, 5, 5}};
        const Edge trigger{1, {}, Macro{Mode::Sequence, {}, loop, {launchStep(secondId)}}};
        QVERIFY(out.apply("board", trigger, 0));
        for (int now : {5, 10, 15, 20, 25})
            QVERIFY(out.advance(now));
        QVERIFY(out.apply("board", {1, {}}, 26));
        for (int now : {30, 35, 40, 1000})
            QVERIFY(out.advance(now));
        QCOMPARE(log.attempts, QStringList({launchId, secondId}));
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A, KEY_B, -KEY_B, KEY_A, -KEY_A}));
        QVERIFY(!out.playing("board"));
    }

    void macroLaunchRepeatGuard()
    {
        using namespace crosspoint::actions;
        Trace t;
        LaunchLog log;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        log.attach(out);
        const auto step = launchStep(launchId, 25, true);
        QVERIFY(out.apply("board", {1, {}, Macro{Mode::Repeat, {step, step}}}, 0));
        QVERIFY(out.advance(25));
        QVERIFY(out.advance(50));
        QCOMPARE(log.attempts.size(), 2); // Each position has its own cooldown.
        QCOMPARE(out.deadline(), 1000);
        log.rejectLaunch = true;
        QVERIFY(out.advance(1000));
        QVERIFY(!out.playing("board"));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.advance(5000));
        QCOMPARE(log.checks.size(), 1);
        QCOMPARE(log.checks.first(), QStringList{launchId});
        QCOMPARE(log.attempts, QStringList({launchId, launchId, launchId}));
        QCOMPARE(t.closes, 0);
    }

    void macroLaunchFailure()
    {
        using namespace crosspoint::actions;
        Trace t;
        LaunchLog log;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        log.attach(out);
        const Edge trigger{1, {}, Macro{Mode::Once, {{{KEY_A}, 5, 5}, launchStep(launchId, 5), {{KEY_B}, 5, 0}}}};
        QVERIFY(out.set("mouse", 1, {BTN_LEFT}));
        QVERIFY(out.apply("board", {2, {}, Macro{Mode::Once, {{{KEY_C}, 100, 0}}}}, 0));
        log.rejectCheck = true;
        QVERIFY(out.apply("board", trigger, 0));
        QCOMPARE(t.events, QList<int>({BTN_LEFT, KEY_C}));
        QVERIFY(log.attempts.isEmpty());
        log.rejectCheck = false;
        log.rejectLaunch = true;
        QVERIFY(out.apply("board", trigger, 10));
        QVERIFY(out.advance(15));
        QVERIFY(out.advance(20));
        QCOMPARE(log.attempts, QStringList{launchId});
        QCOMPARE(out.deadline(), 100);
        QVERIFY(out.advance(100));
        QVERIFY(out.release("mouse"));
        QCOMPARE(t.events, QList<int>({BTN_LEFT, KEY_C, KEY_A, -KEY_A, -KEY_C, -BTN_LEFT}));
        QVERIFY(!out.playing("board"));
        QCOMPARE(t.closes, 0);
    }

    void macroTextParsing()
    {
        using namespace crosspoint::actions;
        const auto value = QStringLiteral(" \tЖ😀\n ");
        QJsonObject row{{"action", "text"}, {"text", value}, {"hold", 0}, {"pause", 83}};
        QJsonObject data{{"type", "macro"}, {"name", "Message"}, {"mode", "once"}, {"delay", 0},
                         {"press", QJsonArray{row}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
        const auto parsed = macro(data);
        QVERIFY(parsed && usesText(*parsed));
        QCOMPARE(parsed->press, QList<Step>({textBlock(value, 83)}));
        QVERIFY(!valid("assign:F1", "text"));
        QVERIFY(!usesText(Macro{Mode::Once, {{{KEY_A}, 10, 0}}}));
        data["delay"] = 60;
        data["press"] = QJsonArray{row, row};
        const auto standard = macro(data);
        QVERIFY(standard);
        QCOMPARE(standard->press, QList<Step>({textBlock(value, 60), textBlock(value)}));
        data["delay"] = 0;
        data["mode"] = "sequence";
        data["press"] = QJsonArray{};
        row["pause"] = 0;
        row["text"] = " \t\n";
        data["hold"] = QJsonArray{row};
        const auto loop = macro(data);
        QVERIFY(loop && usesText(*loop));
        QCOMPARE(loop->hold, QList<Step>({textBlock(" \t\n", 25)}));
        data["hold"] = QJsonArray{};
        data["release"] = QJsonArray{row};
        const auto lift = macro(data);
        QVERIFY(lift && usesText(*lift));
        QCOMPARE(lift->release, QList<Step>({textBlock(" \t\n")}));
    }

    void macroTextValidation()
    {
        using namespace crosspoint::actions;
        const auto limit = QString(4094, u'x') + QStringLiteral("😀");
        const QJsonObject row{{"action", "text"}, {"text", limit}, {"hold", 0}, {"pause", 0}};
        const auto parse = [](const QJsonObject &entry) {
            return macro({{"type", "macro"}, {"name", "Text"}, {"mode", "once"}, {"delay", 0},
                          {"press", QJsonArray{entry}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}});
        };
        QVERIFY(parse(row));
        const QStringList rejected{QString(), limit + "x", QStringLiteral("line\r\n"), QStringLiteral("a\0b"),
                                   QString(1, QChar(0xd800)), QString(1, QChar(0xdc00))};
        for (const auto &text : rejected) {
            auto invalid = row;
            invalid["text"] = text;
            QVERIFY(!parse(invalid));
        }
        const QJsonObject invalidFields{{"text", 17}, {"hold", 1}, {"pause", -1}, {"edge", "down"},
                                        {"ticks", 2}, {"action", "wait"}};
        for (auto it = invalidFields.begin(); it != invalidFields.end(); ++it) {
            auto invalid = row;
            invalid[it.key()] = it.value();
            QVERIFY(!parse(invalid));
        }
        QString problem;
        QVERIFY(!validEdges({Mode::Sequence, {down(KEY_LEFTCTRL, 10)}, {textBlock("x", 25)},
                             {up(KEY_LEFTCTRL)}}, &problem));
        QVERIFY(!problem.isEmpty());
    }

    void macroTextTiming()
    {
        using namespace crosspoint::actions;
        Trace t;
        QStringList sent;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.setTextOutput([&](const QString &scalar) { sent.append(scalar); return true; }));
        QVERIFY(out.start());
        const Edge type{1, {}, Macro{Mode::Once, {textBlock(QStringLiteral("A😀\n\tЖ "), 35), {{KEY_A}, 5, 0}}}};
        QVERIFY(out.apply("board", type, 0));
        QVERIFY(out.apply("board", {1, {}}, 1));
        QCOMPARE(sent, QStringList{"A"});
        QCOMPARE(out.deadline(), 10);
        QVERIFY(out.advance(10));
        QCOMPARE(out.deadline(), 30);
        QVERIFY(out.advance(29));
        QCOMPARE(sent, QStringList({"A", QStringLiteral("😀")}));
        QVERIFY(out.advance(100)); // No burst of overdue characters.
        QCOMPARE(sent.size(), 3);
        QCOMPARE(sent.last(), QStringLiteral("\n"));
        for (int now : {110, 120, 130})
            QVERIFY(out.advance(now));
        QCOMPARE(sent, QStringList({"A", QStringLiteral("😀"), "\n", "\t", QStringLiteral("Ж"), " "}));
        QCOMPARE(out.deadline(), 175);
        QVERIFY(t.events.isEmpty());
        QVERIFY(out.advance(175));
        QVERIFY(out.advance(180));
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A}));
        QCOMPARE(out.deadline(), -1);
    }

    void macroTextCancellation()
    {
        using namespace crosspoint::actions;
        Trace t;
        QString sent;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        QVERIFY(out.setTextOutput([&](const QString &scalar) { sent += scalar; return true; }));
        const Edge type{1, {}, Macro{Mode::Toggle, {textBlock("ab", 5)}}};
        QVERIFY(out.apply("board", type, 0));
        QVERIFY(out.advance(10));
        QVERIFY(out.advance(25));
        QVERIFY(out.apply("board", type, 26));
        QVERIFY(out.advance(35));
        QVERIFY(out.advance(50));
        QCOMPARE(sent, QStringLiteral("abab"));
        QVERIFY(!out.playing("board"));
        QVERIFY(out.apply("board", type, 60));
        QVERIFY(out.cancelMacros("board"));
        QVERIFY(out.advance(80));
        QVERIFY(out.apply("board", type, 90));
        QVERIFY(out.release("board"));
        QVERIFY(out.advance(110));
        QCOMPARE(sent, QStringLiteral("ababaa"));
        QCOMPARE(out.deadline(), -1);
    }

    void macroTextOverlap()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QString sent;
        QVERIFY(out.setTextOutput([&](const QString &scalar) { sent += scalar; return true; }));
        QVERIFY(out.start());
        const Edge first{1, {}, Macro{Mode::Once, {textBlock("AB")}}};
        const Edge second{2, {}, Macro{Mode::Once, {{{KEY_1}, 5, 5}, textBlock("CD")}}};
        QVERIFY(out.apply("board", first, 0));
        QVERIFY(out.apply("board", {1, {}}, 0));
        QVERIFY(out.apply("board", first, 0)); // No deferred text, even in the same slot.
        QVERIFY(out.apply("board", second, 0));
        QVERIFY(out.apply("board", {2, {}}, 1));
        QVERIFY(out.advance(10));
        QVERIFY(out.advance(20));
        QCOMPARE(sent, "AB");
        QVERIFY(t.events.isEmpty() && !out.playing("board"));
        QVERIFY(out.apply("board", second, 30));
        for (int now : {35, 40, 50, 60})
            QVERIFY(out.advance(now));
        QCOMPARE(t.events, QList<int>({KEY_1, -KEY_1}));
        QCOMPARE(sent, "ABCD");
    }

    void macroTextOutputLoss()
    {
        using namespace crosspoint::actions;
        Trace t;
        QString sent;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge prefix{1, {}, Macro{Mode::Once, {down(KEY_LEFTCTRL, 10), up(KEY_LEFTCTRL, 10), textBlock("ABC")}}};
        QVERIFY(!out.apply("board", prefix, 0));
        QVERIFY(!out.error().isEmpty() && t.events.isEmpty());
        QVERIFY(out.setTextOutput([&](const QString &scalar) { sent += scalar; return true; }));
        QVERIFY(!out.apply("board", {1, {}, Macro{Mode::Once, {
            down(KEY_LEFTCTRL, 10), textBlock("No"), up(KEY_LEFTCTRL)}}}, 1));
        QVERIFY(t.events.isEmpty());
        QVERIFY(out.apply("board", {2, {}, Macro{Mode::Once, {{{KEY_B}, 100, 0}}}}, 10));
        QVERIFY(out.apply("board", prefix, 10));
        QVERIFY(out.setTextOutput({}));
        QCOMPARE(out.deadline(), 110);
        QVERIFY(out.advance(110));
        QCOMPARE(t.events, QList<int>({KEY_B, KEY_LEFTCTRL, -KEY_LEFTCTRL, -KEY_B}));
        QVERIFY(sent.isEmpty());
        QVERIFY(out.setTextOutput([&](const QString &scalar) { sent += scalar; return scalar != "B"; }));
        QVERIFY(out.apply("board", prefix, 120));
        QVERIFY(out.advance(130));
        QVERIFY(out.advance(140));
        QVERIFY(!out.advance(150));
        QVERIFY(!out.error().isEmpty() && !out.playing("board"));
        QVERIFY(out.advance(300));
        QCOMPARE(sent, QStringLiteral("AB"));
        QVERIFY(out.apply("board", prefix, 310));
        t.failAt = t.events.size() + 1;
        QVERIFY(!out.setTextOutput({}));
        QCOMPARE(t.closes, 1);
        QCOMPARE(out.deadline(), -1);
    }

    void macroHeldKeys()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge drag{1, {}, Macro{Mode::Once, {down(KEY_LEFTCTRL, 10), down(BTN_LEFT, 10),
            {{KEY_LEFTSHIFT, KEY_A}, 10, 10}, {{}, 10, 0}, {{KEY_PLAYPAUSE}, 0, 10},
            {{}, 0, 10, Wheel::Left}, up(KEY_LEFTCTRL, 10), up(BTN_LEFT)}}};
        QVERIFY(out.apply("board", drag, 0));
        QVERIFY(out.apply("board", {1, {}}, 1));
        for (int now = 10; now <= 60; now += 10) {
            QCOMPARE(out.deadline(), now);
            QVERIFY(out.advance(now));
        }
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, BTN_LEFT, KEY_LEFTSHIFT, KEY_A, -KEY_A,
                                       -KEY_LEFTSHIFT, KEY_PLAYPAUSE, -KEY_PLAYPAUSE}));
        QCOMPARE(t.ticks, QList<Wheel>{Wheel::Left});
        // Release the modifier first. A late wake must not also lift the button.
        QVERIFY(out.advance(1000));
        QCOMPARE(t.events.last(), -KEY_LEFTCTRL);
        QCOMPARE(out.deadline(), 1010);
        QVERIFY(out.advance(1010));
        QCOMPARE(t.events.sliced(8), QList<int>({-KEY_LEFTCTRL, -BTN_LEFT}));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(!out.playing("board"));
    }

    void macroHeldSequence()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge sequence{1, {}, Macro{Mode::Sequence, {down(KEY_LEFTCTRL, 10)},
            {down(KEY_A, 20), up(KEY_A, 10)}, {down(BTN_LEFT, 10), up(KEY_LEFTCTRL, 10), up(BTN_LEFT)}}};
        for (bool quick : {true, false}) {
            t.events.clear();
            QVERIFY(out.apply("board", sequence, 0));
            if (quick)
                QVERIFY(out.apply("board", {1, {}}, 1));
            QVERIFY(out.advance(10));
            QVERIFY(out.advance(30));
            QVERIFY(out.advance(40));
            if (!quick) {
                QVERIFY(out.apply("board", {1, {}}, 41));
                QVERIFY(out.advance(60));
                QVERIFY(out.advance(70));
            }
            const int release = quick ? 40 : 70;
            QVERIFY(out.advance(release + 10));
            QVERIFY(out.advance(release + 20));
            QList<int> expected{KEY_LEFTCTRL, KEY_A, -KEY_A};
            if (!quick)
                expected += QList<int>{KEY_A, -KEY_A};
            expected += QList<int>{BTN_LEFT, -KEY_LEFTCTRL, -BTN_LEFT};
            QCOMPARE(t.events, expected);
            QCOMPARE(out.deadline(), -1);
            QVERIFY(!out.playing("board"));
        }
        const Edge latch{1, {}, Macro{Mode::Sequence, {down(BTN_LEFT, 0)}, {}, {up(BTN_LEFT)}}};
        t.events.clear();
        QVERIFY(out.apply("board", latch, 100));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.playing("board"));
        QVERIFY(out.advance(10000));
        QCOMPARE(t.events, QList<int>{BTN_LEFT});
        QVERIFY(out.apply("board", {1, {}}, 10010));
        QCOMPARE(t.events, QList<int>({BTN_LEFT, -BTN_LEFT}));
        QVERIFY(!out.playing("board"));
    }

    void macroHeldRepeat()
    {
        using namespace crosspoint::actions;
        for (auto mode : {Mode::Repeat, Mode::Toggle}) {
            Trace t;
            Dispatcher out(std::make_unique<Recorder>(t));
            QVERIFY(out.start());
            const Edge trigger{1, {}, Macro{mode, {down(KEY_A, 15), up(KEY_A, 10)}}};
            QVERIFY(out.apply("board", trigger, 0));
            if (mode == Mode::Toggle)
                QVERIFY(out.apply("board", {1, {}}, 1));
            QVERIFY(out.advance(15));
            QVERIFY(out.advance(25));
            QVERIFY(out.apply("board", mode == Mode::Toggle ? trigger : Edge{1, {}}, 26));
            QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A, KEY_A}));
            QVERIFY(out.advance(40));
            QCOMPARE(out.deadline(), 50);
            QVERIFY(out.advance(50));
            QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A, KEY_A, -KEY_A}));
            QVERIFY(!out.playing("board"));
            QCOMPARE(out.deadline(), -1);
        }
    }

    void macroHeldCancellation()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge sequence{1, {}, Macro{Mode::Sequence, {down(KEY_A, 10), down(BTN_LEFT, 10)},
            {{{KEY_LEFTSHIFT, KEY_B}, 40, 10}}, {up(KEY_A, 10), up(BTN_LEFT, 10), {{KEY_PLAYPAUSE}, 0, 0}}}};
        QVERIFY(out.set("mouse", 1, {KEY_A}));
        QVERIFY(out.apply("board", sequence, 0));
        QVERIFY(out.advance(10));
        QVERIFY(out.advance(20));
        QVERIFY(out.cancelMacros("board"));
        QCOMPARE(t.events, QList<int>({KEY_A, BTN_LEFT, KEY_LEFTSHIFT, KEY_B,
                                       -KEY_B, -KEY_LEFTSHIFT, -BTN_LEFT}));
        QVERIFY(out.release("mouse"));
        QCOMPARE(t.events.last(), -KEY_A);
        t.events.clear();
        QVERIFY(out.apply("board", sequence, 100));
        QVERIFY(out.advance(110));
        QVERIFY(!out.set("board", 1, {KEY_A, BTN_LEFT})); // Still invalid as an ordinary chord.
        QVERIFY(out.playing("board"));
        QVERIFY(out.apply("board", {1, {KEY_B}}, 115));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.advance(500));
        QVERIFY(out.release("board"));
        QCOMPARE(t.events, QList<int>({KEY_A, BTN_LEFT, -BTN_LEFT, -KEY_A, KEY_B, -KEY_B}));
    }

    void macroHeldInvalid()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        QVERIFY(out.set("mouse", 1, {KEY_A}));
        for (const Macro &macro : {
                 Macro{Mode::Once, {up(KEY_A)}},
                 Macro{Mode::Repeat, {down(KEY_A, 25)}},
                 Macro{Mode::Once, {down(KEY_A, 10), {{KEY_A}, 10, 0}, up(KEY_A)}},
                 Macro{Mode::Once, {down(BTN_LEFT, 10), {{KEY_RESERVED}, 10, 0}, up(BTN_LEFT)}},
                 Macro{Mode::Once, {down(BTN_LEFT, 10), {{KEY_B}, -1, 0}, up(BTN_LEFT)}}}) {
            QVERIFY(!out.apply("board", {1, {}, macro}, 0));
            QVERIFY(!out.error().isEmpty());
            QVERIFY(!out.playing("board"));
            QCOMPARE(out.deadline(), -1);
        }
        QCOMPARE(t.events, QList<int>{KEY_A});
        QVERIFY(out.release("mouse"));
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A}));
    }

    void macroHeldWriteFailure()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge drag{1, {}, Macro{Mode::Once, {
            down(KEY_LEFTCTRL, 10), down(BTN_LEFT, 10), up(KEY_LEFTCTRL, 10), up(BTN_LEFT)}}};
        t.failAt = 3;
        QVERIFY(out.apply("board", drag, 0));
        QVERIFY(out.advance(10));
        QVERIFY(!out.advance(20));
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, BTN_LEFT, -KEY_LEFTCTRL, -BTN_LEFT, -KEY_LEFTCTRL}));
        QCOMPARE(t.closes, 1);
        QCOMPARE(out.deadline(), -1);
        QVERIFY(!out.playing("board"));
        QVERIFY(out.start());
        QVERIFY(out.apply("board", drag, 100));
        QVERIFY(out.advance(110));
        out.stop();
        QCOMPARE(t.events.sliced(5), QList<int>({KEY_LEFTCTRL, BTN_LEFT, -BTN_LEFT, -KEY_LEFTCTRL}));
    }

    void macroOnce()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        const Edge down{1, {}, Macro{Mode::Once, {{{KEY_LEFTCTRL, KEY_A}, 20, 15},
                                                {{}, 5, 0}, {{KEY_B}, 10, 0}}}};
        QVERIFY(!out.apply("board", down, 0));
        QVERIFY(out.start());
        QVERIFY(out.apply("board", down, 100));
        QVERIFY(out.apply("board", {1, {}}, 102));
        QVERIFY(out.apply("board", down, 103));
        QVERIFY(out.apply("board", {1, {}}, 104));
        QVERIFY(out.apply("board", down, 105)); // One pending press, not a stack.
        QVERIFY(out.playing("board"));
        QCOMPARE(out.deadline(), 120);
        QVERIFY(out.advance(119));
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A}));
        // A late wake releases A and starts the pause from the real wake.
        QVERIFY(out.advance(1000));
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A, -KEY_A, -KEY_LEFTCTRL}));
        QCOMPARE(out.deadline(), 1015);
        QVERIFY(out.advance(1015));
        QCOMPARE(out.deadline(), 1020);
        QCOMPARE(t.events.size(), 4);
        QVERIFY(out.advance(1020));
        QCOMPARE(t.events.last(), KEY_B);
        QVERIFY(out.advance(1030));
        QCOMPARE(t.events.last(), -KEY_B);
        QCOMPARE(out.deadline(), 1031);
        const auto first = t.events;
        for (int now : {1031, 1051, 1066, 1071, 1081})
            QVERIFY(out.advance(now));
        QCOMPARE(t.events, first + first);
        QVERIFY(!out.playing("board"));
        QCOMPARE(out.deadline(), -1);
    }

    void macroRepress()
    {
        using namespace crosspoint::actions;
        for (const auto mode : {Mode::Once, Mode::Repeat, Mode::Toggle, Mode::Sequence}) {
            Trace t;
            Dispatcher out(std::make_unique<Recorder>(t));
            QVERIFY(out.start());
            Macro macro{mode, {{{KEY_A}, 20, 0}}};
            QList<int> pass{KEY_A, -KEY_A};
            if (mode == Mode::Sequence) {
                macro.hold = {{{BTN_LEFT}, 10, 0}};
                macro.release = {{{KEY_B}, 15, 0}};
                pass += QList<int>{BTN_LEFT, -BTN_LEFT, KEY_B, -KEY_B};
            }
            for (int at : {0, 3}) {
                QVERIFY(out.apply("board", {2, {}, macro}, at));
                QVERIFY(out.apply("board", {2, {}}, at + 1));
            }
            QCOMPARE(t.events, QList<int>{KEY_A});
            for (int now = 5; now <= 100; ++now)
                QVERIFY(out.advance(now));
            QCOMPARE(t.events, mode == Mode::Toggle ? pass : pass + pass);
            QVERIFY(!out.playing("board"));
        }
    }

    void macroRepressDuringRelease()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge press{1, {}, Macro{Mode::Sequence, {{{KEY_A}, 5, 0}},
            {{{BTN_LEFT}, 10, 0}}, {{{KEY_B}, 15, 0}}}};
        QVERIFY(out.apply("mouse", press, 0));
        QVERIFY(out.apply("mouse", {1, {}}, 1));
        QVERIFY(out.advance(5));
        QVERIFY(out.advance(15));
        QVERIFY(out.apply("mouse", press, 18)); // Keep holding the second press.
        QCOMPARE(out.deadline(), 30);
        QCOMPARE(t.events.last(), KEY_B);
        for (int now : {30, 31, 36, 46})
            QVERIFY(out.advance(now));
        QVERIFY(out.apply("mouse", {1, {}}, 47));
        QVERIFY(out.advance(56));
        QVERIFY(out.advance(71));
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A, BTN_LEFT, -BTN_LEFT, KEY_B, -KEY_B,
                                      KEY_A, -KEY_A, BTN_LEFT, -BTN_LEFT, BTN_LEFT, -BTN_LEFT, KEY_B, -KEY_B}));
        QVERIFY(!out.playing("mouse"));
    }

    void macroRepressSingleLift()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge press{1, {}, Macro{Mode::Repeat, {{{KEY_A}, 10, 0}}}};
        QVERIFY(out.apply("script", press, 0));
        QVERIFY(out.apply("script", press, 2));
        QVERIFY(out.apply("script", {1, {}}, 4));
        for (int now : {10, 11, 21})
            QVERIFY(out.advance(now));
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A, KEY_A, -KEY_A}));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(!out.playing("script"));
    }

    void macroRepressCancel()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge press{1, {}, Macro{Mode::Once, {{{KEY_LEFTCTRL, KEY_A}, 10, 0}}}};
        QVERIFY(out.set("mouse", 2, {KEY_LEFTCTRL}));
        for (int at : {0, 3}) {
            QVERIFY(out.apply("board", press, at));
            QVERIFY(out.apply("board", {1, {}}, at + 1));
        }
        QVERIFY(out.advance(10));
        QVERIFY(out.playing("board"));
        QVERIFY(out.cancelMacros("board"));
        QVERIFY(out.advance(11));
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A, -KEY_A}));
        QVERIFY(out.releaseAll());
        QCOMPARE(t.events.last(), -KEY_LEFTCTRL);
        QCOMPARE(out.deadline(), -1);
    }

    void macroRepressLaunch()
    {
        using namespace crosspoint::actions;
        Trace t;
        LaunchLog log;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        log.attach(out);
        log.defer = true;
        const Edge press{1, {}, Macro{Mode::Once, {{{KEY_X}, 5, 5}, launchStep(launchId)}}};
        QVERIFY(out.apply("board", press, 0));
        QVERIFY(out.apply("board", {1, {}}, 1));
        QVERIFY(out.advance(5));
        QVERIFY(out.advance(10));
        QCOMPARE(log.tickets.size(), 1);
        QVERIFY(out.apply("board", press, 11));
        QVERIFY(out.apply("board", {1, {}}, 12));
        log.rejectCheck = true;
        out.finishLaunch(log.tickets.first(), true, 15);
        QCOMPARE(out.deadline(), 16);
        QVERIFY(out.advance(16));
        QCOMPARE(log.checks.size(), 2);
        QCOMPARE(log.tickets.size(), 1);
        QCOMPARE(t.events, QList<int>({KEY_X, -KEY_X}));
        QVERIFY(!out.playing("board"));
    }

    void macroRepeatAndToggle()
    {
        using namespace crosspoint::actions;
        for (const auto mode : {Mode::Repeat, Mode::Toggle}) {
            Trace t;
            Dispatcher out(std::make_unique<Recorder>(t));
            QVERIFY(out.start());
            const Edge down{2, {}, Macro{mode, {{{KEY_A}, 5, 0}, {{BTN_LEFT}, 10, 0}}}};
            QVERIFY(out.apply("board", down, 0));
            if (mode == Mode::Toggle)
                QVERIFY(out.apply("board", {2, {}}, 1));
            QVERIFY(out.advance(5));
            QVERIFY(out.advance(15));
            QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A, BTN_LEFT, -BTN_LEFT, KEY_A}));
            // Normal stop requests finish this iteration, including the click.
            QVERIFY(out.apply("board", mode == Mode::Toggle ? down : Edge{2, {}}, 16));
            QCOMPARE(out.deadline(), 20);
            QVERIFY(out.advance(20));
            QVERIFY(out.advance(30));
            QCOMPARE(t.events.sliced(4), QList<int>({KEY_A, -KEY_A, BTN_LEFT, -BTN_LEFT}));
            QCOMPARE(out.deadline(), -1);
            QVERIFY(!out.playing("board"));
        }
    }

    void macroSequence()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge down{1, {}, Macro{Mode::Sequence, {{{KEY_A}, 10, 0}},
            {{{KEY_LEFTSHIFT, KEY_B}, 5, 2}, {{BTN_LEFT}, 3, 0}}, {{{KEY_PLAYPAUSE}, 0, 0}}}};
        const auto cycle = QList<int>({KEY_LEFTSHIFT, KEY_B, -KEY_B, -KEY_LEFTSHIFT, BTN_LEFT, -BTN_LEFT});
        for (bool quick : {true, false}) {
            t.events.clear();
            QVERIFY(out.apply("board", down, 0));
            if (quick)
                QVERIFY(out.apply("board", {1, {}}, 1));
            QVERIFY(out.advance(10));
            QVERIFY(out.advance(15));
            QVERIFY(out.advance(17));
            QVERIFY(out.advance(20));
            if (!quick) {
                // Lift midway through the second hold iteration.
                QVERIFY(out.apply("board", {1, {}}, 21));
                QVERIFY(out.advance(25));
                QVERIFY(out.advance(27));
                QVERIFY(out.advance(30));
            }
            QList<int> expected{KEY_A, -KEY_A};
            expected += cycle;
            if (!quick)
                expected += cycle;
            expected += QList<int>{KEY_PLAYPAUSE, -KEY_PLAYPAUSE};
            QCOMPARE(t.events, expected);
            QCOMPARE(out.deadline(), -1);
            QVERIFY(!out.playing("board"));
        }
    }

    void macroSparseSequence()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge press{1, {}, Macro{Mode::Sequence, {{{KEY_A}, 5, 7}}}};
        const Edge lift{1, {}};
        QVERIFY(out.apply("board", press, 0));
        QVERIFY(out.advance(5));
        QCOMPARE(out.deadline(), 12);
        QVERIFY(out.advance(12));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.advance(4000));
        QVERIFY(out.playing("board"));
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A}));
        QVERIFY(out.apply("board", lift, 4001));
        QVERIFY(!out.playing("board"));

        // A quick second tap queued in the gap has already lifted by
        // the time it starts. Neither pass should wait for another lift.
        QVERIFY(out.apply("board", press, 4010));
        QVERIFY(out.apply("board", lift, 4011));
        QVERIFY(out.advance(4015));
        QVERIFY(out.apply("board", press, 4016));
        QVERIFY(out.apply("board", lift, 4017));
        for (int now : {4022, 4023, 4028, 4035})
            QVERIFY(out.advance(now));
        QVERIFY(!out.playing("board"));
        QCOMPARE(out.deadline(), -1);
        QCOMPARE(t.events.sliced(2), QList<int>({KEY_A, -KEY_A, KEY_A, -KEY_A}));

        // Stop must still find an instant Sequence. Once finishes immediately.
        for (auto mode : {Mode::Sequence, Mode::Once}) {
            QVERIFY(out.apply("mouse", {1, {}, Macro{mode, {{{BTN_LEFT}, 0, 0}}}}, 4100));
            QCOMPARE(out.playing("mouse"), mode == Mode::Sequence);
            QCOMPARE(out.deadline(), -1);
            QVERIFY(out.cancelMacros("mouse"));
            QVERIFY(!out.playing("mouse"));
            QVERIFY(out.apply("mouse", lift, 4101));
        }
        QCOMPARE(t.events.sliced(6), QList<int>({BTN_LEFT, -BTN_LEFT, BTN_LEFT, -BTN_LEFT}));
    }

    void macroIdleLanes()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge lift{1, {}, Macro{Mode::Sequence, {}, {}, {{{KEY_A}, 7, 0}}}};
        QVERIFY(out.apply("board", lift, 0));
        QVERIFY(out.playing("board"));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.advance(4000));
        QVERIFY(t.events.isEmpty());
        QVERIFY(out.apply("board", {1, {}}, 4010));
        QCOMPARE(out.deadline(), 4017);
        QVERIFY(out.advance(4017));
        QCOMPARE(t.events, QList<int>({KEY_A, -KEY_A}));
        QVERIFY(!out.playing("board"));
        const Edge taps{1, {}, Macro{Mode::Repeat, {{{KEY_PLAYPAUSE}, 0, 0}}}};
        QVERIFY(out.apply("board", taps, 4020));
        QCOMPARE(out.deadline(), 4021);
        QVERIFY(out.advance(9000));
        QCOMPARE(t.events.size(), 6); // Only one additional tap.
        QVERIFY(out.apply("board", {1, {}}, 9000));
        QVERIFY(out.advance(9001));
        QCOMPARE(t.events.size(), 6);
        QCOMPARE(out.deadline(), -1);
    }

    void macroCancellation()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge sequence{1, {}, Macro{Mode::Sequence, {}, {{{KEY_LEFTCTRL, KEY_A}, 15, 0}},
                                        {{{KEY_PLAYPAUSE}, 0, 0}}}};
        const Edge repeat{2, {}, Macro{Mode::Repeat, {{{BTN_LEFT}, 5, 5}}}};
        QVERIFY(out.apply("board", {4, {KEY_LEFTCTRL}}, 0));
        QVERIFY(out.apply("board", sequence, 0));
        QVERIFY(out.apply("mouse", repeat, 0));
        QCOMPARE(out.deadline(), 5);
        QVERIFY(out.cancelMacros("board"));
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A, BTN_LEFT, -KEY_A}));
        QVERIFY(!out.playing("board"));
        QVERIFY(out.playing("mouse"));
        QVERIFY(out.advance(5));
        QCOMPARE(out.deadline(), 10);
        QVERIFY(out.release("mouse"));
        QCOMPARE(out.deadline(), -1);
        QVERIFY(out.apply("board", {4, {}}, 6));
        QVERIFY(out.apply("board", sequence, 7));
        QVERIFY(out.apply("board", {1, {KEY_B}}, 8)); // Other layer replaces the macro.
        QVERIFY(!out.playing("board"));
        QVERIFY(out.advance(1000));
        QVERIFY(out.release("board"));
        QCOMPARE(t.events.sliced(4), QList<int>({-BTN_LEFT, -KEY_LEFTCTRL,
                KEY_LEFTCTRL, KEY_A, -KEY_A, -KEY_LEFTCTRL, KEY_B, -KEY_B}));
        QVERIFY(out.apply("board", sequence, 1001));
        out.stop();
        QVERIFY(!out.playing("board"));
        QCOMPARE(out.deadline(), -1);
        QCOMPARE(t.events.last(), -KEY_LEFTCTRL);
    }

    void overlappingMacros()
    {
        using namespace crosspoint::actions;
        for (const auto &mouse : {QStringLiteral("a-mouse"), QStringLiteral("z-mouse")}) {
            Trace t;
            Dispatcher out(std::make_unique<Recorder>(t));
            QVERIFY(out.start());
            // Control numbers and device IDs sort differently on each run.
            // A named macro also shares the virtual output with both units.
            const Edge chord{2, {}, Macro{Mode::Once, {{{KEY_LEFTCTRL, KEY_A}, 500, 0}}}};
            const Edge click{4, {}, Macro{Mode::Once, {{{BTN_LEFT}, 500, 0}}}};
            const Edge letter{1, {}, Macro{Mode::Once, {{{KEY_B}, 500, 0}}}};
            const Edge scroll{8, {}, {}, {}, {}, Wheel::Right};
            QVERIFY(out.set(mouse, 16, {KEY_LEFTSHIFT}));
            QVERIFY(out.apply("board", chord, 0));
            QVERIFY(out.apply("board", click, 1));
            QVERIFY(out.set("player", KEY_C, {KEY_C}));
            QVERIFY(out.apply(mouse, letter, 2));
            QVERIFY(out.apply(mouse, scroll, 3));
            QVERIFY(out.cancelAllMacros("player"));
            QCOMPARE(t.events, QList<int>({KEY_LEFTSHIFT, KEY_LEFTCTRL, KEY_A, BTN_LEFT, KEY_C, KEY_B,
                                           -KEY_B, -KEY_C, -BTN_LEFT, -KEY_A, -KEY_LEFTCTRL}));
            QVERIFY(!out.playing("board") && !out.playing(mouse));
            QVERIFY(out.advance(103));
            QCOMPARE(t.ticks, QList<Wheel>({Wheel::Right, Wheel::Right}));
            QVERIFY(out.releaseAll());
            QCOMPARE(t.events.last(), -KEY_LEFTSHIFT);
            QCOMPARE(out.deadline(), -1);

            t.events.clear();
            QVERIFY(out.apply("board", chord, 200));
            QVERIFY(out.set(mouse, 16, {KEY_LEFTCTRL}));
            QVERIFY(out.apply("board", click, 201));
            QVERIFY(out.apply(mouse, letter, 202));
            QVERIFY(out.cancelMacros("board"));
            QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A, BTN_LEFT, KEY_B, -BTN_LEFT, -KEY_A}));
            QVERIFY(!out.playing("board") && out.playing(mouse));
            QVERIFY(out.releaseAll());
            QCOMPARE(t.events.sliced(6), QList<int>({-KEY_B, -KEY_LEFTCTRL}));
            QVERIFY(out.advance(1000));
            QCOMPARE(out.deadline(), -1);
        }
    }

    void heldAcrossProfileChange()
    {
        using namespace crosspoint::actions;
        const auto chord = [](const QString &action) {
            const QJsonObject step{{"action", action}, {"hold", 500}, {"pause", 0}};
            const QJsonObject once{{"type", "macro"}, {"name", "Hold"}, {"mode", "once"}, {"delay", 0},
                                   {"press", QJsonArray{step}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
            return once.toVariantMap();
        };
        const auto keyboard = compile({{"assign:F1", "layer"}, {"assign:F2", chord("Ctrl+key:A")}}, false);
        const auto mouse = compile({{"g7", chord("Ctrl+key:B")}}, true);
        const auto gameKeys = compile({{"assign:F1", "layer"}, {"assign:F2", "key:C"}}, false);
        const auto gameButtons = compile({{"sharedButtonShift", true}, {"g7", "key:X"}, {"layer:g7", "key:Y"}}, true);
        QVERIFY(keyboard && mouse && gameKeys && gameButtons);

        Trace trace;
        Dispatcher out(std::make_unique<Recorder>(trace));
        QVERIFY(out.start());
        Held row, buttons;
        Buttons report;
        qint64 now = 0;
        const auto send = [&](const QString &unit, const QList<Edge> &edges) {
            for (const auto &edge : edges)
                QVERIFY(out.apply(unit, edge, now));
        };
        const auto mouseReport = [&](int mask, const Map &map) {
            report.update(mask, map.selectors, true, row.selecting());
            send("mouse", buttons.dispatch(report, map, Dispatch::All));
        };
        constexpr int g7 = 1 << 10;
        send("keyboard", row.update(2, *keyboard, true));
        mouseReport(g7, *mouse);
        send("keyboard", row.update(1, *keyboard, true));
        send("keyboard", row.update(3, *keyboard, true)); // Queue another pass while holding G-Shift.
        QVERIFY(row.selecting());
        QCOMPARE(trace.events, QList<int>({KEY_LEFTCTRL, KEY_A, KEY_B}));

        QVERIFY(out.releaseAll());
        row.cancel();
        buttons.cancel();
        report.cancel();
        now = 1000;
        QVERIFY(out.advance(now));
        QCOMPARE(out.deadline(), -1);
        QCOMPARE(trace.events.sliced(3), QList<int>({-KEY_B, -KEY_A, -KEY_LEFTCTRL}));
        trace.events.clear();

        // Duplicate snapshots cannot replay a hold or select the new layer.
        send("keyboard", row.update(3, *gameKeys, true));
        mouseReport(g7, *gameButtons);
        QVERIFY(trace.events.isEmpty());
        mouseReport(0, *gameButtons);
        mouseReport(g7, *gameButtons);
        send("keyboard", row.update(0, *gameKeys, true));
        send("keyboard", row.update(1, *gameKeys, true));
        mouseReport(0, *gameButtons);
        mouseReport(g7, *gameButtons);
        send("keyboard", row.update(0, *gameKeys, true));
        mouseReport(0, *gameButtons);
        QCOMPARE(trace.events, QList<int>({KEY_X, -KEY_X, KEY_Y, -KEY_Y}));
    }

    void cancelPendingMacros()
    {
        using namespace crosspoint::actions;
        for (bool launchOnly : {false, true}) {
            Trace t;
            QList<quint64> checks, cancelled;
            Dispatcher out(std::make_unique<Recorder>(t));
            QVERIFY(out.start());
            out.setExternalOutput([&](const QString &, const QStringList &, quint64 check, qint64) {
                checks.append(check);
            }, [&](quint64 ticket) {
                cancelled.append(ticket);
                // A provider can finish a different pending request while
                // being cancelled. Neither prefix may reach the device.
                for (const auto check : std::as_const(checks))
                    QVERIFY(out.finishCheck(check, [](const QString &, quint64, qint64) { return true; }, 2));
            });
            const Edge launch{1, {}, Macro{Mode::Once, {{{KEY_A}, 30, 0}, launchStep(launchId)}}};
            QVERIFY(out.apply("board", launch, 0));
            QVERIFY(out.apply("mouse", launch, 1));
            QCOMPARE(checks.size(), 2);
            QVERIFY(launchOnly ? out.cancelLaunches() : out.cancelAllMacros());
            QCOMPARE(cancelled, checks);
            QVERIFY(t.events.isEmpty());
            QCOMPARE(out.deadline(), -1);
        }
    }

    void macroWriteFailure()
    {
        using namespace crosspoint::actions;
        Trace t;
        Dispatcher out(std::make_unique<Recorder>(t));
        QVERIFY(out.start());
        const Edge down{1, {}, Macro{Mode::Toggle, {{{KEY_A}, 10, 0}, {{KEY_B}, 10, 0}}}};
        QVERIFY(out.apply("board", down, 0));
        QVERIFY(out.apply("mouse", down, 1));
        t.failAt = 2; // The mouse keeps A held while B fails to press.
        QVERIFY(!out.advance(10));
        QCOMPARE(t.events, QList<int>({KEY_A, KEY_B, -KEY_B, -KEY_A}));
        QVERIFY(!out.playing("board") && !out.playing("mouse"));
        QVERIFY(!out.error().isEmpty());
        QCOMPARE(out.deadline(), -1);
        QCOMPARE(t.closes, 1);
        QVERIFY(out.start());
        QVERIFY(out.apply("board", down, 20));
        t.failAt = 6;
        QVERIFY(!out.cancelMacros("board"));
        QCOMPARE(t.closes, 2);
        QCOMPARE(out.deadline(), -1);
    }

    void sharedKeys()
    {
        Trace t;
        Dispatcher output(std::make_unique<Recorder>(t));
        QVERIFY(output.start());
        QVERIFY(output.set("board", 1, {KEY_LEFTCTRL, KEY_A}));
        QVERIFY(output.set("board", 1, {KEY_LEFTCTRL, KEY_A}));
        QVERIFY(output.set("mouse", 1, {KEY_LEFTCTRL, KEY_LEFTSHIFT, BTN_LEFT}));
        QVERIFY(output.set("board", 2, {KEY_A}));
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A, KEY_LEFTSHIFT, BTN_LEFT}));
        QVERIFY(output.set("board", 1, {}));
        QCOMPARE(t.events.size(), 4);
        output.release("board");
        QCOMPARE(t.events.last(), -KEY_A);
        output.release("board");
        output.release("unknown");
        QVERIFY(output.set("mouse", 1, {}));
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A, KEY_LEFTSHIFT, BTN_LEFT,
                                      -KEY_A, -BTN_LEFT, -KEY_LEFTSHIFT, -KEY_LEFTCTRL}));
    }

    void dropUnit()
    {
        Trace t;
        Dispatcher output(std::make_unique<Recorder>(t));
        QVERIFY(output.start());
        QVERIFY(output.set("mouse", 0, {KEY_LEFTCTRL}));
        QVERIFY(output.set("board", 0, {KEY_LEFTCTRL, KEY_LEFTSHIFT}));
        QVERIFY(output.set("board", 1, {KEY_A}));
        output.release("board");
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_A, -KEY_A, -KEY_LEFTSHIFT}));
        output.release("mouse");
        QCOMPARE(t.events.last(), -KEY_LEFTCTRL);
    }

    void replaceAndValidate()
    {
        Trace t;
        Dispatcher output(std::make_unique<Recorder>(t));
        QVERIFY(output.start());
        QVERIFY(output.set("board", 0, {KEY_LEFTCTRL, KEY_A}));
        QVERIFY(!output.set({}, 0, {KEY_B}));
        QVERIFY(!output.set("board", -1, {KEY_A}));
        QVERIFY(!output.set("board", 0, {KEY_LEFTSHIFT, KEY_RESERVED}));
        QVERIFY(!output.set("board", 0, {KEY_FN}));
        QVERIFY(!output.set("board", 0, {KEY_LEFTSHIFT, KEY_CNT}));
        QVERIFY(!output.set("board", 0, {KEY_LEFTCTRL, KEY_LEFTCTRL}));
        QVERIFY(!output.set("board", 0, {KEY_B, KEY_LEFTSHIFT}));
        QVERIFY(!output.error().isEmpty());
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A}));
        QVERIFY(output.set("board", 0, {KEY_LEFTCTRL, KEY_B}));
        QVERIFY(output.error().isEmpty());
        QVERIFY(output.set("board", 0, {KEY_LEFTSHIFT, KEY_B}));
        output.stop();
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_A, -KEY_A, KEY_B, -KEY_B, -KEY_LEFTCTRL,
                                      KEY_LEFTSHIFT, KEY_B, -KEY_B, -KEY_LEFTSHIFT}));
    }

    void failedPress()
    {
        Trace t;
        Dispatcher output(std::make_unique<Recorder>(t));
        QVERIFY(output.start());
        QVERIFY(output.set("mouse", 6, {KEY_LEFTCTRL}));
        t.failAt = 3;
        QVERIFY(!output.set("board", 2, {KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_B}));
        QCOMPARE(t.events, QList<int>({KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_B,
                                      -KEY_B, -KEY_LEFTSHIFT, -KEY_LEFTCTRL}));
        QVERIFY(!output.error().isEmpty());
        QCOMPARE(t.closes, 1);
        QVERIFY(!output.set("board", 1, {KEY_A}));
        QVERIFY(output.start());
        QVERIFY(output.set("mouse", 6, {KEY_LEFTCTRL}));
        QCOMPARE(t.events.last(), KEY_LEFTCTRL);
        output.stop();
        QCOMPARE(t.events.last(), -KEY_LEFTCTRL);
        QCOMPARE(t.closes, 2);
    }

    void failedRelease()
    {
        Trace t;
        Dispatcher output(std::make_unique<Recorder>(t));
        QVERIFY(output.start());
        QVERIFY(output.set("board", 1, {KEY_LEFTSHIFT, BTN_LEFT}));
        t.failAt = 3;
        QVERIFY(!output.release("board"));
        QCOMPARE(t.events, QList<int>({KEY_LEFTSHIFT, BTN_LEFT, -BTN_LEFT, -BTN_LEFT, -KEY_LEFTSHIFT}));
        QVERIFY(!output.error().isEmpty());
        QCOMPARE(t.closes, 1);
        output.stop();
        QCOMPARE(t.closes, 1);
    }

    void shutdown()
    {
        Trace t;
        {
            Dispatcher output(std::make_unique<Recorder>(t));
            QVERIFY(output.start());
            QVERIFY(output.set("board", 0, {KEY_PLAYPAUSE}));
            QVERIFY(output.set("board", 1, {KEY_LEFTCTRL, KEY_B}));
            QVERIFY(output.set("mouse", 0, {KEY_LEFTCTRL, BTN_LEFT}));
            t.failAt = 5;
        }
        QCOMPARE(t.events, QList<int>({KEY_PLAYPAUSE, KEY_LEFTCTRL, KEY_B, BTN_LEFT,
                                      -BTN_LEFT, -KEY_B, -KEY_LEFTCTRL, -KEY_PLAYPAUSE}));
        QCOMPARE(t.closes, 1);
    }
};

QTEST_GUILESS_MAIN(DispatchTest)
#include "dispatch.moc"
