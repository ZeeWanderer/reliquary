#include "drawer.h"
#include "drafts.h"
#include <QDir>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QAbstractItemModelTester>
#include <QElapsedTimer>
#include <QLockFile>
#include <QSignalSpy>
#include <QTest>
import reliquary.jobs;

#define check(condition) do { if (!(condition)) qFatal("Failed line %d: %s",__LINE__,#condition); } while (false)

int main(int argc,char **argv)
{
    QCoreApplication app(argc,argv);
    reliquary::jobs::DrainOnExit drain;
    QTemporaryDir state;
    check(state.isValid());
    qputenv("XDG_STATE_HOME",state.path().toUtf8());
    qputenv("XDG_CONFIG_HOME",state.path().toUtf8());
    {
        QTemporaryDir root;
        Drawer drawer(root.path(),Drawer::Mode::Fixture);
        const QString valid=R"({"version":1,"app":"tracker","name":"Ink: test","base":"carbon","overrides":{"sheet.ink":"#FFFFFF","paper.grain":0.4}})";
        const auto choice=drawer.decodeFinish(valid);
        check(choice.value("name")=="Ink: test");
        check(drawer.decodeFinish(choice.value("source").toString())==choice);
        for (const auto &invalid : {
                QString(valid).replace("tracker","library"),QString(valid).replace("carbon","missing"),
                QString(valid).replace("#FFFFFF","#FFFFFFFF"),QString(valid).replace("#FFFFFF","red"),
                QString(valid).replace("0.4","true"),QString(valid).replace("0.4","1.2"),
                QString(valid).replace("0.4","-1"),QString(valid).replace("0.4","{}"),
                QString(valid).replace("0.4","[1]"),QString(valid).replace("sheet.ink","shader"),
                QString(valid).replace("0.4",R"(0.3,"paper.grain":0.5)"),
                QString(valid).replace("0.4",R"(0.3,"paper.\u0067rain":0.5)"),
                QString(valid).replace(R"("version":1)",R"("version":2,"version":1)"),
                QString(valid).replace("Ink: test",R"(\u202ETest)"),
                valid+QString(65536,' '),valid+" garbage"})
            check(drawer.decodeFinish(invalid).contains("error"));
        const auto original=drawer.preferences();
        auto changed=original;
        changed["finish"]=choice.value("source");
        check(drawer.savePreferences(changed,original).isEmpty());
        check(!drawer.savePreferences(original,original).isEmpty());
        Drawer next(root.path(),Drawer::Mode::Fixture);
        check(next.preferences()==changed);
        check(next.savePreferences(original,changed).isEmpty());
    }
    {
        QTemporaryDir root, other;
        Drafts first, second;
        first.attach(root.path());
        const auto key = first.createKey();
        const QVariantMap entry{{"key",key},{"creating",true},{"fields",QVariantMap{{"progress","S2E"}}},{"offset",72}};
        first.put(key,entry);
        check(first.flush());
        const QDir files(state.filePath("tracker/drafts"));
        const auto list = files.entryInfoList({"*.json"},QDir::Files);
        check(list.size()==1 && !(list.first().permissions() & (QFile::ReadGroup|QFile::ReadOther)));
        check(QDir(root.path()).entryList(QDir::Files).isEmpty());
        second.attach(other.path());
        check(second.keys().isEmpty());
        second.attach(root.path());
        check(second.keys()==QStringList{key} && second.get(key)==entry);
        first.remove(key);
        check(first.flush() && !QFileInfo::exists(list.first().filePath()));
        second.put(key,{{"title","Stale writer"}});
        check(!second.flush());
        second.remove(key);
        check(second.flush());
        QFile damaged(list.first().filePath());
        check(damaged.open(QIODevice::WriteOnly));
        const QByteArray invalid = R"({"version":1,"drafts":[{"key":"new-a","creating":true,"fields":{}},{}]})";
        check(damaged.write(invalid)==invalid.size());
        damaged.close();
        Drafts recovered;
        recovered.attach(root.path());
        check(recovered.keys().isEmpty());
        recovered.put(key,entry);
        check(!recovered.flush());
        recovered.remove(key);
        check(recovered.flush());
        check(damaged.open(QIODevice::ReadOnly) && damaged.readAll()==invalid);
    }
    {
        QTemporaryDir root;
        Drawer recent(root.path(),Drawer::Mode::Fixture);
        QAbstractItemModelTester model(&recent,QAbstractItemModelTester::FailureReportingMode::Fatal);
        for (const auto *title : {"One","Two","Three"}) {
            check(recent.edit({{"title",title},{"status","active"},{"kind","novel"}},true));
            QTest::qWait(3);
        }
        QPersistentModelIndex first(recent.index(2));
        QSignalSpy resets(&recent,&Drawer::modelReset);
        QSignalSpy moves(&recent,&Drawer::rowsMoved);
        recent.step(2,false);
        recent.step(2,false);
        recent.step(2,false,true);
        check(recent.selected()==2 && first.row()==2 && recent.current()["title"]=="One");
        check(recent.current()["progress"]=="1" && resets.isEmpty() && moves.isEmpty());
        const auto saved = recent.current()["updated"];
        QTest::qWait(3);
        check(recent.edit({{"title","One"}},false) && recent.current()["updated"]==saved);
        recent.filter("","","","Recent",true);
        check(recent.selected()==0 && recent.current()["title"]=="One");
        recent.selectRow(1);
        resets.clear();
        check(recent.edit({{"archived",true}},false) && resets.isEmpty());
        check(recent.archivedCounts()["novel"]==1 && recent.archivedCounts()[""]==1);
        check(recent.selected()==-1 && recent.current().isEmpty());
        recent.selectRow(1);
        check(recent.current()["title"]=="Two");
        const auto draft = recent.current();
        const auto id = draft["id"].toString(), revision = draft["revision"].toString();
        check(!revision.isEmpty());
        recent.filter("One","","","Recent");
        check(recent.rowCount()==1 && recent.current().isEmpty());
        check(!recent.saveDraft("missing",revision,{{"title","Unexpected"}}));
        check(recent.saveDraft(id,revision,{{"title","Second"}}));
        check(recent.rowCount()==1 && recent.current().isEmpty());
        check(!recent.saveDraft(id,revision,{{"title","Stale"}}));
        recent.filter("Second","","","Recent");
        check(recent.rowCount()==1 && recent.current()["id"]==id);
        const auto latest = recent.current()["revision"].toString();
        recent.filter("Absent","","","Recent");
        check(!recent.rowCount());
        check(recent.saveDraft(id,latest,{{"title","Absent"}}));
        check(recent.rowCount()==1 && recent.current()["id"]==id && recent.total()==2);
        recent.filter("","","","Title");
        const auto visible = recent.current()["revision"].toString();
        recent.selectRow(1);
        check(recent.current()["title"]=="One");
        check(recent.saveDraft(id,visible,{{"title","Two"}}));
        check(recent.current()["id"]==id && recent.selected()==1);
    }
    QTemporaryDir temp;
    Drawer drawer(temp.path(),Drawer::Mode::Fixture);
    QAbstractItemModelTester tester(&drawer,QAbstractItemModelTester::FailureReportingMode::Fatal);
    QString error;
    QObject::connect(&drawer,&Drawer::notice,[&](QString text){error=text;});
    drawer.reload();
    QVariantList ids;
    for (auto id : {"23","97","142"}) ids << QVariantMap{{"id",id},{"role","season"},{"total",12},{"watched",0}};
    check(drawer.edit({{"title","Three seasons"},{"status","active"},{"kind","anime"},
                       {"parts",ids},{"progress","2x4"}},true));
    check(drawer.rowCount()==1 && drawer.reviews()==1);
    check(drawer.edit({{"status","on-hold"}},false));
    check(drawer.current()["position"]=="S2E4");
    auto parts = drawer.project(ids,drawer.current()["progress"].toString());
    check(parts.size()==3 && parts[0].toMap()["watched"]==12 && parts[1].toMap()["watched"]==4);
    check(drawer.edit({{"trackParts",true},{"parts",parts}},false));
    check(drawer.reviews()==0);
    drawer.step(0,false);
    check(drawer.current()["position"]=="S2E5");
    check(drawer.progress("2x4",true));
    drawer.step(0,true);
    check(!drawer.current().contains("repeat"));
    drawer.filter("https://anilist.co/anime/97/example","on-hold","anime","Title");
    check(drawer.rowCount()==1);
    drawer.filter("anilist:9","","","Recent");
    check(drawer.rowCount()==0);
    drawer.filter("","","","Recent");
    check(drawer.edit({{"archived",true}},false) && !drawer.rowCount());
    drawer.filter("","archive","","Type");
    check(drawer.selected()==-1);
    drawer.selectRow(0);
    check(drawer.rowCount()==1 && drawer.current()["position"]=="S2E5");
    drawer.step(0,false);
    check(drawer.current()["position"]=="S2E5");
    check(drawer.edit({{"archived",false}},false));
    drawer.filter("","","","Recent");
    check(drawer.edit({{"title","Fiction"},{"kind","novel"},{"progress","7.39"},{"status","active"}},true));
    check(drawer.rowCount()==2 && drawer.selected()==0);
    drawer.step(0,false);
    check(drawer.current()["position"]=="7.40");
    Drawer other(temp.path(),Drawer::Mode::Fixture);
    other.reload();
    other.filter("Fiction","","","Title");
    check(other.current().isEmpty());
    other.selectRow(0);
    check(other.current()["position"]=="7.40");
    other.step(0,false);
    drawer.step(0,false);
    check(error.contains("changed on disk"));
    drawer.reload();
    check(drawer.current()["position"]=="7.41");

    // An ordinary edit keeps delegates alive, even when it changes order.
    drawer.filter("","","","Title");
    drawer.selectRow(0);
    QSignalSpy resets(&drawer,&Drawer::modelReset);
    QSignalSpy changes(&drawer,&Drawer::dataChanged);
    QSignalSpy moves(&drawer,&Drawer::rowsMoved);
    QPersistentModelIndex book(drawer.index(0));
    check(drawer.edit({{"title","Zoo"}},false));
    check(book.row()==1 && drawer.selected()==1 && moves.size()==1);
    check(drawer.edit({{"title","Aardvark"}},false));
    check(book.row()==0 && drawer.selected()==0 && moves.size()==2);
    drawer.step(0,false);
    check(book.data(Qt::UserRole).toMap()["position"]=="7.42");
    check(resets.isEmpty() && changes.size()==3);

    // Leaving a filter clears the visible selection and invalidates
    // the edited card's search text, even with the same query.
    drawer.filter("a","","","Title");
    check(drawer.rowCount()==2);
    QSignalSpy removes(&drawer,&Drawer::rowsRemoved);
    check(drawer.edit({{"title","Zinc"}},false));
    check(removes.size()==1 && drawer.rowCount()==1 && drawer.current().isEmpty());
    drawer.filter("zinc","","","Title");
    check(drawer.rowCount()==1 && drawer.selected()==0);
    drawer.filter("","active","","Recent");
    check(drawer.edit({{"status","planned"}},false));
    check(!drawer.rowCount() && drawer.selected()==-1);
    drawer.filter("","planned","","Recent");
    drawer.step(0,false);
    check(!drawer.rowCount());
    drawer.filter("","active","","Recent");
    check(drawer.current()["position"]=="7.43");

    QLockFile lock(drawer.path()+"/.write.lock");
    check(lock.tryLock());
    QElapsedTimer elapsed;
    elapsed.start();
    check(!drawer.progress("42",false) && elapsed.elapsed()<500);
    check(drawer.current()["position"]=="7.43" && error.contains("busy"));
    lock.unlock();

    QTemporaryDir destination;
    Drawer fixture(destination.path(),Drawer::Mode::Fixture);
    check(fixture.edit({{"title","Another catalogue"},{"kind","movie"},{"status","planned"}},true));
    other.watch();
    other.openCatalogue(destination.path());
    check(other.loading() && other.busy() && other.path()==temp.path());
    check(!other.edit({{"title","Never written"}},false));
    check(QTest::qWaitFor([&]{return !other.busy();}));
    check(other.path()==destination.path() && other.current().isEmpty());
    other.selectRow(0);
    check(other.current()["title"]=="Another catalogue");
    QSignalSpy reports(&other,&Drawer::report);
    other.openCatalogue(destination.filePath("tracker.json"));
    check(QTest::qWaitFor([&]{return !other.busy();}));
    check(reports.size()==1 && other.path()==destination.path() && other.rowCount()==1);
    QSignalSpy reloads(&other,&Drawer::modelReset);
    other.reload();
    check(other.loading() && QTest::qWaitFor([&]{return !other.loading();}));
    check(reloads.isEmpty());
}
