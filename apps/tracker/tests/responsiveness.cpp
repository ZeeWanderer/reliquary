#include "account.h"
#include "drawer.h"
#include "drafts.h"
#include <QCoreApplication>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSemaphore>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>
#include <memory>
#include <stop_token>
import reliquary.jobs;
import reliquary.settings;

#define check(condition) do { if (!(condition)) qFatal("Failed line %d: %s",__LINE__,#condition); } while (false)

namespace {
using namespace reliquary::jobs;

// Hold an earlier command, never the event thread. This makes the delay
// deterministic even when the test catalogue fits entirely in the page cache.
struct Gate {
    QSemaphore started, resume;
    static std::shared_ptr<Gate> hold(QObject *owner, const QString &resource, Lane lane=Lane::Write)
    {
        auto gate = std::make_shared<Gate>();
        check(submit(owner,"test.hold",lane,Priority::Control,[gate](std::stop_token) -> Delivery {
            gate->started.release();
            gate->resume.acquire();
            return {};
        },{.resource=resource}));
        check(QTest::qWaitFor([&] { return gate->started.available()>0; }));
        return gate;
    }
};

void heartbeat()
{
    QTimer pulses;
    QSignalSpy ticks(&pulses,&QTimer::timeout);
    pulses.start(5);
    check(QTest::qWaitFor([&] { return ticks.size()>=4; },1000));
}
}

void checkResponsiveness(const QString &path, const QUrl &source)
{
    Drawer external(path,Drawer::Mode::Fixture);
    check(external.edit({{"title","One"},{"kind","anime"},{"status","active"}},true));
    const auto first = external.current()["id"].toString();
    check(external.edit({{"title","Two"},{"kind","anime"},{"status","active"}},true));
    const auto second = external.current()["id"].toString();
    QSettings{}.setValue("catalogue",path);
    QSettings{}.setValue("startup/order","Title");
    auto startup = Gate::hold(&external,{},Lane::Settings);
    reliquary::startSettings();

    {
        Drawer explicitCatalogue(path);
        explicitCatalogue.watch();
        check(QTest::qWaitFor([&]{return !explicitCatalogue.busy() && explicitCatalogue.total()==2;}));
        check(!reliquary::settingsLoaded());
    }
    Drawer drawer(QString{});
    drawer.watch();
    Account account;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"drawer",QVariant::fromValue(&drawer)},
        {"account",QVariant::fromValue(&account)},{"demo",false},{"rememberWindow",false}});
    engine.load(source);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    check(window && QTest::qWaitForWindowActive(window));
    const auto capture = QCoreApplication::arguments().value(3);
    auto snapshot = [&](const QString &name) {
        if (capture.isEmpty()) return;
        QTest::qWait(75);
        check(window->grabWindow().save(capture+"/"+name+".png"));
    };
    auto *search = window->findChild<QQuickItem *>("searchBox");
    check(drawer.loading() && !drawer.refreshing() && search);
    search->setProperty("text","One");
    heartbeat();
    snapshot("startup");
    startup->resume.release();
    check(QTest::qWaitFor([&] { return !drawer.busy() && drawer.total()==2; }));
    check(QTest::qWaitFor([&] { return drawer.rowCount()==1 && drawer.rowId(0)==first; }));
    check(search->property("text")=="One");
    search->setProperty("text","");
    check(QTest::qWaitFor([&] { return drawer.rowCount()==2 && drawer.rowId(0)==first; }));
    check(drawer.path()==path);
    auto *drafts = qobject_cast<Drafts *>(drawer.drafts());
    auto *title = window->findChild<QQuickItem *>("cardTitle");
    check(title && drafts);

    // A delayed acknowledgement may refresh its original row, never the
    // selection that the user moved to in the meantime.
    auto card = Gate::hold(window,path);
    drawer.selectCard(first);
    title->forceActiveFocus();
    title->setProperty("text","New title");
    QTest::keyClick(window,Qt::Key_S,Qt::ControlModifier);
    check(drawer.saving() && !drawer.refreshing() && drafts->contains(first));
    check(QMetaObject::invokeMethod(window,"inspectRow",Q_ARG(QVariant,1)));
    heartbeat();
    check(drawer.saving() && drawer.current()["id"]==second && drawer.member(first)["title"]=="One");
    check(title->property("text")=="Two");
    snapshot("saving");
    card->resume.release();
    check(QTest::qWaitFor([&] { return !drawer.saving(); }));
    check(drawer.member(first)["title"]=="New title" && drawer.current()["id"]==second);
    check(!drafts->contains(first) && title->property("text")=="Two");

    auto folder = Gate::hold(window,path);
    QVariantList order{QVariantMap{{"name","Release"},{"ids",QStringList{first,second}}}};
    check(!drawer.saveFolder({{"title","Shows"},{"stock","Sky"},{"orders",order},{"order",0}}).isEmpty());
    heartbeat();
    check(drawer.saving() && drawer.folders().isEmpty());
    folder->resume.release();
    check(QTest::qWaitFor([&] { return !drawer.saving() && drawer.folders().size()==1; }));

    auto settings = Gate::hold(window,{},Lane::Settings);
    const auto before = drawer.preferences();
    auto changed = before;
    changed["stock"] = "Sage";
    drawer.applyPreferences(changed,before,false,{});
    heartbeat();
    check(drawer.saving() && drawer.preferences()==before);
    settings->resume.release();
    check(QTest::qWaitFor([&] { return !drawer.saving() && drawer.preferences()==changed; }));

    // Close and reopen Settings before its first read has finished. Only
    // the second snapshot may set the new window's baseline.
    auto reading = Gate::hold(window,{},Lane::Settings);
    QSignalSpy loads(&drawer,&Drawer::preferencesLoaded);
    drawer.reloadPreferences();
    check(submit(window,"test.change-stock",Lane::Settings,Priority::Control,[](std::stop_token) -> Delivery {
        QSettings{}.setValue("appearance/stock","Sky");
        return {};
    }));
    drawer.reloadPreferences();
    reading->resume.release();
    check(QTest::qWaitFor([&] { return drawer.preferences().value("stock")=="Sky"; }));
    check(loads.size()==1 && loads.first().first().toString().isEmpty());

    // Simulate a successful MCP edit while a desktop write is admitted but
    // has not reached Store. Closing must resume only after success.
    drawer.selectCard(second);
    title->forceActiveFocus();
    title->setProperty("text","Desktop");
    auto conflict = Gate::hold(window,path);
    QTest::keyClick(window,Qt::Key_S,Qt::ControlModifier);
    check(drawer.saving() && drafts->contains(second));
    // Esc cannot discard a submitted draft. While a close is waiting,
    // the same key belongs exclusively to the pending close.
    QTest::keyClick(window,Qt::Key_Escape);
    check(window->property("writing").toBool() && drafts->contains(second));
    check(!window->close() && window->property("closePending").toBool());
    snapshot("closing");
    QTest::keyClick(window,Qt::Key_Escape);
    check(!window->property("closePending").toBool() && drafts->contains(second));
    check(!window->close());
    check(external.edit({{"title","Concurrent"}}));
    heartbeat();
    conflict->resume.release();
    check(QTest::qWaitFor([&] { return !drawer.saving(); }));
    check(window->isVisible() && !window->property("closePending").toBool());
    check(drafts->contains(second) && title->property("text")=="Desktop");
    snapshot("conflict");

    auto draft = Gate::hold(window,Drafts::read(path).file);
    title->setProperty("text","Recovery");
    check(!window->close());
    check(window->isVisible() && drafts->inFlight());
    heartbeat();
    title->setProperty("text","Most recent");
    check(!window->property("closePending").toBool());
    draft->resume.release();
    check(QTest::qWaitFor([&] { return !drafts->inFlight(); }));
    check(window->isVisible());
    window->close();
    check(QTest::qWaitFor([&] { return !window->isVisible(); }));
    const auto recovered = Drafts::read(path);
    check(recovered.entries.value(second)["fields"].toMap()["title"]=="Most recent");
    external.reload();
    external.selectCard(second);
    check(external.current()["title"]=="Concurrent");
}
