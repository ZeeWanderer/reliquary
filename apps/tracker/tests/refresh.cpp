#include "drawer.h"
#include <QFile>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>
#include <thread>

#define check(condition) do { if (!(condition)) qFatal("Refresh check failed at %d: %s",__LINE__,#condition); } while (false)

namespace {
class Reply final : public QNetworkReply {
    QByteArray body;
    qint64 pos = 0;
public:
    Reply(const QNetworkRequest &request, QByteArray data, QObject *parent) :
        QNetworkReply(parent), body(std::move(data))
    {
        setRequest(request);
        setUrl(request.url());
        if (request.url().path().endsWith("/404")) {
            setAttribute(QNetworkRequest::HttpStatusCodeAttribute,404);
            setError(QNetworkReply::ContentNotFoundError,"Unknown show");
        }
        open(ReadOnly);
        QTimer::singleShot(15,this,[this] {
            setFinished(true);
            emit readyRead();
            emit finished();
        });
    }
    void abort() override { setFinished(true); }
    qint64 bytesAvailable() const override { return body.size()-pos+QIODevice::bytesAvailable(); }
    qint64 readData(char *dest,qint64 size) override {
        const auto n = std::min(size,static_cast<qint64>(body.size()-pos));
        if (n<=0) return -1;
        memcpy(dest,body.constData()+pos,n);
        pos += n;
        return n;
    }
};

class Provider final : public QNetworkAccessManager {
    QNetworkReply *createRequest(Operation,const QNetworkRequest &request,QIODevice *payload) override {
        if (request.url().host()=="api.themoviedb.org") {
            check(QUrlQuery(request.url()).queryItemValue("api_key")=="sample-key");
            if (request.url().path()=="/3/find/tt1234567") {
                check(QUrlQuery(request.url()).queryItemValue("external_source")=="imdb_id");
                return new Reply(request,R"({"movie_results":[{"id":42}],"tv_results":[{"id":32}]})",this);
            }
            if (request.url().path()=="/3/find/tt7654321")
                return new Reply(request,R"({"movie_results":[{"id":32}],"tv_results":[]})",this);
            check(request.url().path()=="/3/tv/32" || request.url().path()=="/3/tv/404");
            return new Reply(request,R"({"id":32,"seasons":[],"last_episode_to_air":{"season_number":2,"episode_number":4}})",this);
        }
        check(payload && request.url().host()=="graphql.anilist.co");
        const auto args = QJsonDocument::fromJson(payload->readAll()).object()["variables"].toObject();
        if (args.contains("name")) {
            check(args["name"]=="reader");
            if (args["type"]=="MANGA")
                return new Reply(request,R"({"data":{"MediaListCollection":{"hasNextChunk":false,"lists":[]}}})",this);
            QJsonArray titles;
            int number = 0;
            for (auto name : {"The Glass Airship","Night Ferry","Somewhere Beyond the Orchard",
                              "A Cartographer’s Winter","Lantern Street","The Indigo Map","Meridian","Clockwork Coast"}) {
                ++number;
                QJsonObject media{{"id",number},{"type","ANIME"},{"episodes",12},
                                  {"title",QJsonObject{{"english",name}}}};
                titles << QJsonObject{{"mediaId",number},{"media",media},{"progress",number+3},
                                      {"status",number==3 ? "REPEATING" : number==4 ? "PAUSED" : "CURRENT"}};
            }
            QJsonObject collection{{"hasNextChunk",false},{"lists",QJsonArray{QJsonObject{{"entries",titles}}}}};
            QJsonObject data{{"MediaListCollection",collection}};
            return new Reply(request,QJsonDocument(QJsonObject{{"data",data}}).toJson(),this);
        }
        QJsonArray entries;
        if (args["ids"].toArray()==QJsonArray{810,811}) {
            return new Reply(request,R"({"data":{"Page":{"media":[
                {"id":811,"type":"ANIME","episodes":12,"status":"RELEASING","nextAiringEpisode":{"episode":4}},
                {"id":810,"type":"ANIME","episodes":11,"status":"FINISHED"}
            ]}}})",this);
        }
        for (auto id : args["ids"].toArray())
            entries << QJsonObject{{"id",id},{"type","MANGA"},{"chapters",50}};
        check(entries.size()==50);
        QJsonObject page{{"media",entries}};
        QJsonObject data{{"Page",page}};
        return new Reply(request,QJsonDocument(QJsonObject{{"data",data}}).toJson(),this);
    }
};
}

QNetworkAccessManager *testProvider() { return new Provider; }

void checkRefresh(QQuickWindow *window, Drawer &drawer)
{
    for (int i=0; i<1311; ++i) {
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QJsonObject card{{"version",1},{"id",id},{"title",QString("Book %1").arg(i,4,10,QLatin1Char('0'))},
            {"kind","manga"},{"status","active"},{"progress","2"}};
        if (i<50)
            card["parts"] = QJsonArray{QJsonObject{{"id",QString::number(i+1)},{"role","season"},{"total",0},{"watched",0}}};
        QFile file(drawer.path()+"/cards/"+id+".json");
        check(file.open(QIODevice::WriteOnly));
        check(file.write(QJsonDocument(card).toJson())>0);
    }
    drawer.reload();
    check(drawer.current().isEmpty());
    drawer.selectRow(0);
    auto *pane = window->findChild<QQuickItem *>("catalogueScroll");
    check(pane && QTest::qWaitFor([&]{return pane->property("travel").toDouble()>80000;}));
    QTest::qWait(120);
    QSignalSpy resets(&drawer,&Drawer::modelReset);
    QSignalSpy changes(&drawer,&Drawer::dataChanged);
    QElapsedTimer gap;
    qint64 worst = 0;
    int ticks = 0;
    QTimer pulse;
    QObject::connect(&pulse,&QTimer::timeout,[&]{worst=std::max(worst,gap.restart()); ++ticks;});
    pulse.start(10);
    gap.start();
    // Hold the writer lock like a competing process or slow disk. The GUI
    // must continue drawing and accepting input before the write can finish.
    QLockFile lock(drawer.path()+"/.write.lock");
    check(lock.tryLock());
    std::jthread release([&]{QThread::msleep(220); lock.unlock();});
    drawer.refreshVisible();
    check(drawer.busy() && drawer.refreshing());
    check(!drawer.edit({{"title","Do not apply this during refresh"}},false));
    const auto pt=pane->mapToScene(pane->boundingRect().center()).toPoint();
    QTest::wheelEvent(window,pt,{0,-120});
    const bool scrolledDuringWrite=QTest::qWaitFor([&]{return pane->property("offset").toDouble()>1 && drawer.busy();},200);
    check(QTest::qWaitFor([&]{return !drawer.busy();},15000));
    pulse.stop();
    qInfo() << "Worst timer gap (ms)" << worst << "ticks" << ticks << "scroll during contention"
            << scrolledDuringWrite << "resets" << resets.size() << "change signals" << changes.size();
    check(scrolledDuringWrite && ticks>=5);
    check(resets.isEmpty() && !changes.isEmpty());
    check(drawer.current()["available"]=="50");
    check(pane->property("offset").toDouble()>1);
    // Rechecking an identical batch must not publish new revisions, bump a
    // release above a personal edit or disturb the viewport.
    QTest::qWait(300);
    const auto offset = pane->property("offset");
    const auto current = drawer.current();
    check(!current.contains("updated"));
    changes.clear();
    drawer.refreshVisible();
    check(QTest::qWaitFor([&]{return !drawer.busy();}));
    check(changes.isEmpty() && resets.isEmpty() && drawer.current()==current);
    check(pane->property("offset")==offset);

    check(drawer.edit({{"title","Show"},{"kind","series"},{"links",QStringList{"https://imdb.com/title/tt1234567/"}},{"status","active"}},true));
    check(drawer.current()["canRefresh"].toBool());
    QSignalSpy required(&drawer,&Drawer::tmdbRequired);
    drawer.refresh();
    check(!drawer.busy() && required.size()==1);
    check(drawer.saveTmdbKey("sample-key"));
    drawer.refresh();
    QTest::qWait(90);
    drawer.stopRefresh();
    check(!drawer.busy() && !drawer.refreshing() && !drawer.current().contains("tmdb"));
    drawer.refresh();
    check(QTest::qWaitFor([&]{return !drawer.busy();}));
    check(drawer.current()["available"]=="S2E4" && drawer.current()["tmdb"]=="32");
    drawer.refresh();
    drawer.stopRefresh();
    check(!drawer.busy());

    // One expired TMDB ID or oversized group must not abort other checks.
    QVariantList parts;
    for (int i=1; i<=51; ++i)
        parts << QVariantMap{{"id",QString::number(i)},{"role","season"},{"total",0},{"watched",0}};
    check(drawer.edit({{"title","Long group"},{"kind","anime"},{"status","planned"},{"parts",parts}},true));
    check(drawer.edit({{"title","Missing"},{"kind","series"},{"tmdb","404"},{"status","active"}},true));
    check(drawer.edit({{"title","Film"},{"kind","series"},{"imdb","tt7654321"},{"status","active"}},true));
    drawer.filter("","","","Title");
    QSignalSpy reports(&drawer,&Drawer::report);
    drawer.refreshVisible();
    check(QTest::qWaitFor([&]{return !drawer.busy();},8000));
    check(reports.size()==1);
    const auto report = reports.first().first().toString();
    check(report.contains("53 of 53 checked") && report.contains("Missing") && report.contains("Long group"));
    check(report.contains("Film") && report.contains("No unique TV series"));
    check(drawer.saveTmdbKey("") && !drawer.tmdbConfigured());

    // A bulk check must update the same grouped projection as a single
    // sheet refresh, with an identical second response producing no write.
    QVariantList split{QVariantMap{{"id","810"},{"role","season"},{"total",11},{"watched",0}},
                       QVariantMap{{"id","811"},{"role","cour"},{"total",12},{"watched",0}}};
    check(drawer.edit({{"title","Northbound"},{"kind","anime"},{"status","active"},{"parts",split},
                       {"partsReviewed",true},{"progress","S01E09"},{"repeat","S01E02"}},true));
    drawer.filter("Northbound","","anime","Recent");
    drawer.selectRow(0);
    check(drawer.rowCount()==1);
    const auto before = drawer.current();
    drawer.refreshVisible();
    check(QTest::qWaitFor([&]{return !drawer.busy();}));
    const auto after = drawer.current();
    check(after["available"]=="S01E14" && after["fresh"].toBool() && !after["review"].toBool());
    check(after["updated"]==before["updated"] && after["position"]==before["position"] && after["repeat"]==before["repeat"]);
    drawer.refresh();
    check(QTest::qWaitFor([&]{return !drawer.busy();}));
    check(drawer.current()==after);
}
