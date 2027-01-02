#include "browser.h"
#include "historymodel.h"
#include "testhome.h"
#include "workspace.h"
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

import reliquary.jobs;
import refspec.git;

#define check(condition) do { if (!(condition)) qFatal("Failed line %d: %s",__LINE__,#condition); } while (false)

static QString git(const QStringList &args,const QByteArray &data={})
{
    QProcess p;
    p.start("git",args);
    if (!data.isEmpty()) check(p.write(data)==data.size());
    p.closeWriteChannel();
    check(p.waitForFinished(10000));
    if (p.exitCode()) qFatal("%s: %s",qPrintable(args.first()),p.readAllStandardError().constData());
    return QString::fromLatin1(p.readAllStandardOutput().trimmed());
}

// Three paths meet at dev. The archive path crosses their join, moves
// left one column, then continues independently down to the common base.
static void repository()
{
    git({"init","-q","-b","main"});
    QByteArray input;
    const auto commit=[&](int mark,const QByteArray &subject,int parent) {
        input+="commit refs/heads/main\nmark :"+QByteArray::number(mark)
            +"\ncommitter Avery Lee <test@example.invalid> "+QByteArray::number(1700000000+mark*60)
            +" +0000\ndata "+QByteArray::number(subject.size())+"\n"+subject+"\n";
        if (parent) input+="from :"+QByteArray::number(parent)+"\n";
        if (mark==134) input+="merge :131\nmerge :128\n";
        input+="\n";
    };
    for (int n=1;n<125;++n) commit(n,"Mix "+QByteArray::number(n),n-1);
    commit(125,"Common base",124);
    commit(126,"Measure playback latency",125);
    commit(127,"Tune the mixer",126);
    commit(128,"Replay the old mix",127);
    commit(129,"Share the mixer between tracks",125);
    commit(130,"Release the original mixer",129);
    commit(131,"Keep the pre-rebase mix",129);
    commit(132,"Expose mixer settings",129);
    commit(133,"Keep bands aligned",132);
    commit(134,"Keep the original and rebased mixes",133);
    // Put dev exactly at the start of page two in an extended walk.
    const int last=129+refspec::batchSize;
    for (int n=135;n<=last;++n) commit(n,"Extra mix",n-1);
    // Independent roots disappear from the left, exposing previously
    // hidden paths at the right edge of an unusually wide merge.
    const int width=refspec::graphColumns+3;
    for (int i=1;i<=width;++i) {
        input+="reset refs/heads/main\n\n";
        commit(last+i,"Root "+QByteArray::number(i),0);
    }
    commit(last+width+1,"Wide merge",last+width);
    input.chop(1);
    for (int i=width-1;i>=1;--i) input+="merge :"+QByteArray::number(last+i)+"\n";
    input+="\nreset refs/test/wide\nfrom :"+QByteArray::number(last+width+1)+"\n\n";
    input+="reset refs/test/extended\nfrom :"+QByteArray::number(last)+"\n\n"
           "reset refs/heads/main\nfrom :134\n\nreset refs/remotes/origin/main\nfrom :134\n\n"
           "reset refs/heads/prior\nfrom :131\n\nreset refs/heads/release\nfrom :130\n\n"
           "reset refs/heads/backup/mixer-settings-before-the-rebase\nfrom :131\n\n"
           "reset refs/heads/prior-audio\nfrom :131\n\nreset refs/heads/prior-renderer\nfrom :131\n\n"
           "reset refs/heads/dev\nfrom :129\n\nreset refs/heads/archive\nfrom :128\n\n"
           "reset refs/remotes/origin/release\nfrom :130\n\nreset refs/remotes/upstream/release\nfrom :130\n\n"
           "reset refs/remotes/origin/dev\nfrom :129\n\nreset refs/remotes/upstream/dev\nfrom :129\n\n"
           "reset refs/remotes/origin/audio\nfrom :127\n\nreset refs/remotes/upstream/audio\nfrom :127\n\n"
           "reset refs/tags/v2.1\nfrom :126\n\ndone\n";
    git({"fast-import","--quiet","--force"},input);
    git({"remote","add","origin","../mirror"});
    git({"remote","add","upstream","../upstream"});
    git({"branch","--set-upstream-to=origin/main","main"});
}

static void pages(const QString &root)
{
    refspec::Cursor cursor{git({"rev-parse","refs/test/extended"})};
    cursor.tips={cursor.start,git({"rev-parse","release"})};
    cursor.merged=true;
    const auto first=refspec::history(root,cursor,{});
    const auto second=refspec::history(root,first.next,{});
    const auto blocks=refspec::historyIndex(root,cursor,{});
    check(blocks.size()>=2 && second.rows==refspec::history(root,cursor,{},blocks.at(1)).rows);
    const auto join=second.rows.first().toMap(), archive=second.rows.at(1).toMap();
    check(join["id"]==git({"rev-parse","dev"}) && archive["id"]==git({"rev-parse","archive"}));
    check(join["column"]==0 && archive["column"]==1 && archive["ink"]!=join["ink"]);
    QSet<int> paths,inks;
    bool shifted=false;
    const auto edges=join["edges"].toList();
    for (const auto &value : edges) {
        const auto edge=value.toMap();
        if (edge["upper"].toBool() && edge["to"]==0) {
            paths.insert(edge["pathId"].toInt());
            inks.insert(edge["ink"].toInt());
        }
        if (edge["from"]==2) {
            check(edge["pathId"]==archive["pathId"] && edge["ink"]==archive["ink"]);
            if (!edge["upper"].toBool() && edge["to"]==1) shifted=true;
        }
    }
    check(paths.size()==3 && inks.size()==3 && shifted);
    bool continues=false;
    for (const auto &item : first.rows.last().toMap()["edges"].toList()) {
        const auto edge=item.toMap();
        if (!edge["upper"].toBool() && edge["to"]==2)
            continues=edge["pathId"]==archive["pathId"] && edge["ink"]==archive["ink"];
    }
    check(continues);
    cursor.mode="message";
    cursor.query="Replay the old mix";
    const auto match=refspec::history(root,cursor,{}).rows.first().toMap();
    check(match["pathId"]==-1 && match["edges"].toList().isEmpty());

    refspec::Cursor wide{git({"rev-parse","refs/test/wide"})};
    const auto rows=refspec::history(root,wide,{}).rows;
    check(rows.size()==refspec::graphColumns+4);
    QMap<int,int> colors;
    for (int i=1;i<rows.size();++i) {
        const auto row=rows.at(i).toMap();
        check(row["column"]==0);
        QSet<int> visible;
        for (const auto &item : row["edges"].toList()) {
            const auto edge=item.toMap();
            if (!edge["upper"].toBool()) continue;
            const int path=edge["pathId"].toInt(), ink=edge["ink"].toInt();
            check(ink>=0 && ink<refspec::graphColumns && colors.value(path,ink)==ink);
            colors.insert(path,ink);
            visible.insert(ink);
        }
        check(visible.size()==qMin(refspec::graphColumns,rows.size()-i));
    }
    wide.firstParent=true;
    check(refspec::history(root,wide,{}).rows.size()==2);
}

static QQuickItem *findItem(QQuickItem *parent,const QString &name)
{
    if (!parent->isVisible()) return nullptr;
    if (parent->objectName()==name) return parent;
    for (auto *item : parent->childItems())
        if (auto *match=findItem(item,name)) return match;
    return nullptr;
}

int main(int argc,char **argv)
{
    QTemporaryDir sandbox;
    const auto home=testHome(sandbox);
    QGuiApplication app(argc,argv);
    app.setOrganizationName("refspec-test");
    Browser::configureUi();
    reliquary::jobs::DrainOnExit drain;
    check(home.mkdir("Mixer") && QDir::setCurrent("Mixer"));
    repository();
    const auto root=QDir::currentPath();
    pages(root);

    Browser browser;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"browser",QVariant::fromValue(&browser)},{"rememberWindow",false}});
    engine.load(QUrl::fromLocalFile(app.arguments().at(1)));
    auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    check(window && QTest::qWaitForWindowExposed(window));
    window->resize(1536,1000);
    browser.open(root);
    const auto find=[&](const QString &name){return findItem(window->contentItem(),name);};
    const auto archive=git({"rev-parse","archive"});
    check(QTest::qWaitFor([&]{return !browser.busy() && browser.history()->row(6)["id"]==archive &&
                                   find("revision-6");},10000));
    auto *panel=find("historyPanel"), *row=find("revision-6"), *badge=find("badge-heads-archive");
    check(panel && row && badge && row->property("leader").toBool());
    check(!find("revision-1")->property("leader").toBool());
    // Branches use the same label color on different paths.
    auto *release=find("badge-heads-release"), *other=find("revision-4");
    check(release && other && badge->property("ink")==release->property("ink"));
    check(row->property("pathInk")!=other->property("pathInk"));
    const auto shot=[&](const QString &name) {
        if (!qEnvironmentVariableIsSet("REFSPEC_SHOTS")) return;
        QTest::qWait(180);
        check(window->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/"+name+".png"));
    };
    const int selection=browser.selected();
    const auto trace=[&]{return panel->property("tracedPath").toInt();};
    const int path=browser.history()->row(6)["pathId"].toInt();
    const auto subject=row->mapToScene({row->width()/2,row->height()/2}).toPoint();
    QTest::mouseMove(window,subject);
    check(QTest::qWaitFor([&]{return trace()==-1;}));
    shot("history");
    QTest::mouseMove(window,badge->mapToScene(badge->boundingRect().center()).toPoint());
    check(QTest::qWaitFor([&]{return trace()==path;}));
    shot("traced");
    const auto dot=row->property("dotX").toReal();
    const auto guide=(dot+panel->property("graph").toReal())/2;
    QTest::mouseMove(window,row->mapToScene({guide,row->height()/2}).toPoint());
    check(QTest::qWaitFor([&]{return trace()==path;}));
    QTest::mouseMove(window,row->mapToScene({dot,row->height()/2}).toPoint());
    check(QTest::qWaitFor([&]{return trace()==path;}));
    QTest::mouseMove(window,subject);
    check(QTest::qWaitFor([&]{return trace()==-1;}) && browser.selected()==selection);

    // Full labels and dots need no popover. A shortened label or an
    // overflow count must still reveal the names while its path is lit.
    const QString branch="backup/mixer-settings-before-the-rebase";
    auto *label=find("badge-heads-"+branch), *extra=find("moreRefs-3");
    auto *hint=window->property("hints").value<QObject *>();
    check(label && label->property("shortened").toBool() && extra && extra->width()>0 && hint);
    const int prior=browser.history()->row(3)["pathId"].toInt();
    const auto reveal=[&](QQuickItem *item,const char *field,const QString &name){
        QTest::mouseMove(window,item->mapToScene(item->boundingRect().center()).toPoint());
        check(QTest::qWaitFor([&]{return trace()==prior && hint->property("visible").toBool() &&
                                        hint->property(field).toString().contains(name);}));
    };
    reveal(label,"text",branch);
    reveal(extra,"detail","prior-renderer");
    check(hint->property("detail").toString().contains("prior-audio"));
    shot("overflow");
    // The same boundary determines hover feedback and context menu scope.
    check(release->property("suffix").toInt()>0);
    const auto width=release->width();
    QTest::mouseMove(window,release->mapToScene({8,release->height()/2}).toPoint());
    check(QTest::qWaitFor([&]{return release->property("hovered").toBool() && !release->property("overRemote").toBool();}));
    QTest::mouseMove(window,release->mapToScene({width-8,release->height()/2}).toPoint());
    check(QTest::qWaitFor([&]{return release->property("overRemote").toBool() &&
        hint->property("visible").toBool() && hint->property("text")=="origin/release";}));
    check(release->width()==width && trace()==browser.history()->row(4)["pathId"].toInt());
    shot("remote");
    QTest::mouseMove(window,subject);
    check(QTest::qWaitFor([&]{return trace()==-1;}) && browser.selected()==selection);
}
