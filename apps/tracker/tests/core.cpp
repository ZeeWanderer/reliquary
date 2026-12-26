#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QUrl>
#include <atomic>
#include <memory>
#include <stdexcept>
import tracker.store;
import tracker.providers;
import tracker.comparison;
using namespace tracker;
#define check(condition) do { if (!(condition)) qFatal("Failed line %d: %s",__LINE__,#condition); } while (false)
template<class F> void rejects(F action) {
    try { action(); } catch (const std::exception &) { return; }
    qFatal("Expected an error");
}
int main(int argc, char **argv)
{
    QCoreApplication app(argc,argv);
    Card book{{"version",1},{"title","Title"},{"kind","novel"},{"status","active"},{"progress","7.19"},{"repeat","7.18"}};
    check(advance(book,true) && !book.contains("repeat"));
    check(advance(book) && position(book)=="7.20");
    check(retreat(book) && position(book)=="7.19");
    setProgress(book,"1");
    check(retreat(book) && position(book).isEmpty() && !retreat(book));
    setProgress(book,"ch 2.E");
    check(!advance(book) && !retreat(book));
    book["kind"]="manga";
    setProgress(book,"42.5");
    check(retreat(book) && position(book)=="42");
    setProgress(book,"42.5");
    check(advance(book) && position(book)=="43");
    check(!safeUrl("file:///etc/passwd") && safeUrl("https://example.com"));
    QTemporaryDir temp;
    QDir base(temp.path());
    const auto missing = base.filePath(".tracker");
    rejects([&]{Store absent(missing, Store::Mode::Existing);});
    check(!QDir(missing).exists());
    Store store(missing);
    check(QFile::remove(missing+"/.gitignore"));
    Store existingOnly(missing,Store::Mode::Existing);
    check(!QFile::exists(missing+"/.gitignore"));
    auto invalid = book;
    invalid["aliases"]=QJsonArray{42};
    rejects([&]{validate(invalid);});
    Card boundary{{"kind","series"},{"progress","S1E9999999"}};
    check(!advance(boundary));
    check(QDir(store.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot)==QStringList{"cards"});
    QJsonArray releases;
    for (auto id : {"20","30","40"})
        releases << Card{{"id",id},{"role","season"},{"total",0},{"watched",0}};
    store.save(Card{{"version",1},{"title","Test"},{"kind","anime"},{"status","active"},
                    {"progress","S1E14"},{"parts",releases},{"notes","Body"}});
    QStringList errors;
    auto first = store.load(errors).first();
    auto card = first.card;
    check(needsReview(card) && position(card)=="S1E14" && card["notes"]=="Body");
    auto parts = card["parts"].toArray();
    auto set = [&](int i,QString role,int total,int count) {
        auto p = parts[i].toObject(); p["role"]=role; p["total"]=total; p["watched"]=count; parts[i]=p;
    };
    set(1,"extra",1,1); set(2,"cour",12,0);
    rejects([&]{distribute(parts,{1,14});});
    set(0,"season",12,0);
    card["parts"]=distribute(parts,{1,14});
    card["trackParts"]=true;
    auto linked = card;
    linked["imdb"]="tt1234567";
    linked["links"]=QJsonArray{"https://www.royalroad.com/fiction/100","https://reader.example.org/story?id=55"};
    const auto badges = sites(linked);
    check(badges.size()==6 && badges[0].toObject()["name"]=="Royal Road");
    check(badges[1].toObject()["name"]=="reader.example.org" && badges[2].toObject()["name"]=="IMDb");
    check(badges[3].toObject()["name"]=="AniList" && badges[3].toObject()["detail"]=="Season 1");
    check(badges[4].toObject()["detail"]=="Extra 1" && badges[5].toObject()["detail"]=="S1 · Cour 2");
    check(!badges[0].toObject().contains("provider") && badges[2].toObject()["provider"]=="imdb");
    check(badges[3].toObject()["season"]==1 && !badges[4].toObject().contains("season") &&
          !badges[5].toObject().contains("season"));
    auto editions = linked;
    auto mapped = editions["parts"].toArray();
    mapped << Card{{"id","50"},{"role","season"},{"name","Return to Port"},{"total",12},{"watched",0}};
    editions["parts"] = mapped;
    editions["links"] = QJsonArray{"https://anilist.co/anime/50/Return-to-Port", "https://tmdb.org/tv/123-show",
                                   "https://imdb.com/name/nm1234567", "https://imdb.com.example/title/tt1234567"};
    const auto editionSites = sites(editions);
    check(editionSites[0].toObject()["provider"]=="anilist" && editionSites[0].toObject()["season"]==2);
    check(editionSites[0].toObject()["detail"]=="Return to Port" && editionSites[1].toObject()["provider"]=="tmdb");
    check(!editionSites[2].toObject().contains("provider") && !editionSites[3].toObject().contains("provider"));
    editions["trackParts"] = false;
    check(!sites(editions)[0].toObject().contains("season"));
    editions["parts"] = QJsonArray{mapped.last()};
    editions["trackParts"] = true;
    check(!sites(editions)[0].toObject().contains("season"));
    check(position(card)=="S1E14" && card["parts"].toArray()[1].toObject()["watched"]==1);
    check(advance(card) && position(card)=="S1E15");
    auto rewind = card;
    for (int i=0; i<3; ++i) check(retreat(rewind));
    check(position(rewind)=="S1E12" && rewind["parts"].toArray()[1].toObject()["watched"]==1);
    rejects([&]{ distribute(parts,{1,25}); });
    rejects([&]{ applyMetadata(card,{}); });
    store.save(card,first.revision);
    rejects([&]{ store.save(first.card,first.revision); });
    check(position(store.load(errors).first().card)=="S1E15");
    check(errors.isEmpty());

    rejects([&]{parseExport({});});
    const auto exported = parseExport(Card{{"lists",QJsonArray{
        Card{{"series_id",40},{"status",0},{"progress",9},{"progress_volume",0}}}}});
    auto entry = exported.first().toObject();
    entry["media"] = Card{{"id",40},{"type","ANIME"},{"episodes",12},{"title",Card{{"english","Release"}}}};
    const auto existing = store.load(errors);
    auto offers = compareAccount(existing,{entry});
    check(offers.size()==1 && offers[0].description["action"]=="Keep furthest");
    check(offers[0].description["part"]==3 && offers[0].description["localProgress"]=="Ep 3");
    check(offers[0].description["localState"]=="active" && offers[0].description["localName"]=="Test");
    check(position(offers[0].change)=="S1E21");
    check(compareAccount({existing.first(),existing.first()},{entry}).first().description.contains("warning"));
    check(compareAccount({first},{entry}).first().description.contains("warning"));
    check(compareAccount({},{entry}).first().description["action"]=="Add card");
    entry["progress"]=1;
    check(compareAccount(existing,{entry}).isEmpty());
    const auto media = QJsonDocument::fromJson(R"({"data":{"Page":{"media":[
        {"id":20,"type":"ANIME","episodes":12,"status":"FINISHED"},
        {"id":30,"type":"ANIME","episodes":1,"status":"FINISHED"},
        {"id":40,"type":"ANIME","episodes":12,"status":"RELEASING","nextAiringEpisode":{"episode":7}}
    ]}}})").object();
    const auto refreshed = applyMetadata(card,media);
    check(position(refreshed)=="S1E15" && latest(refreshed)=="S1E18" && hasNew(refreshed));
    const auto partial = QJsonDocument::fromJson(R"({"data":{"Page":{"media":[
        {"id":20,"type":"ANIME"},{"id":30,"type":"ANIME"},{"id":40,"type":"ANIME","episodes":null}
    ]}}})").object();
    check(applyMetadata(refreshed,partial)==refreshed);
    // A single progress mark can span several releases. An announced
    // continuation has a length, but contributes no aired episodes yet.
    auto group = Card{{"kind","anime"},{"progress","S02E03"},{"latest","S2E4"},
                      {"seasons",Card{{"1",12},{"2",12}}},{"parts",releases}};
    auto observations = QJsonArray{
        Card{{"id",40},{"type","ANIME"},{"episodes",12},{"status","NOT_YET_RELEASED"}},
        Card{{"id",20},{"type","ANIME"},{"episodes",12},{"status","FINISHED"}},
        Card{{"id",30},{"type","ANIME"},{"episodes",12},{"status","FINISHED"}}};
    const auto response = [&]{return Card{{"data",Card{{"Page",Card{{"media",observations}}}}}};};
    const auto current = applyMetadata(group,response());
    check(position(current)=="S02E03" && latest(current)=="S02E12" && hasNew(current));
    check(current["latest"]=="S2E12" && current["parts"].toArray().last().toObject()["released"]==0);
    check(applyMetadata(current,response())==current && needsReview(current));
    auto ordered = current["parts"].toArray();
    auto tail = ordered.last().toObject();
    tail["role"]="cour"; ordered[2]=tail;
    const auto confirmed = editCard(current,{{"parts",ordered},{"partsReviewed",true},{"trackParts",false}});
    check(!needsReview(confirmed) && confirmed["seasons"].toObject()["2"]==24);
    // Compare progress against the same numbering as Latest. A local
    // episode in a continuation is never a season-one mark.
    auto mappedOffers = compareAccount({Record{confirmed,{}}},{entry});
    check(mappedOffers.size()==1 && mappedOffers.first().description["remotePosition"]=="S02E13");
    check(position(mappedOffers.first().change)=="S02E13" && latest(mappedOffers.first().change)=="S02E12");
    check(compareAccount({Record{mappedOffers.first().change,{}}},{entry}).isEmpty());
    observations[0]=Card{{"id",40},{"type","ANIME"},{"status","RELEASING"},{"nextAiringEpisode",Card{{"episode",4}}}};
    const auto running = applyMetadata(confirmed,response());
    check(latest(running)=="S02E15" && position(running)==position(current));
    check(applyMetadata(running,partial)==running);
    observations[0]=Card{{"id",40},{"type","ANIME"},{"nextAiringEpisode",Card{{"episode",1}}}};
    check(latest(applyMetadata(running,response()))=="S02E12");
    observations[0]=Card{{"id",40},{"type","ANIME"},{"episodes",12},{"nextAiringEpisode",Card{{"episode",15}}}};
    rejects([&]{applyMetadata(running,response());});
    observations[0]=observations.at(1);
    rejects([&]{applyMetadata(running,response());});
    auto legacy = running;
    legacy.remove("partsReviewed");
    legacy["latest"]="S2E15";
    legacy["parts"]=current["parts"];
    check(latest(legacy)=="S02E15");
    check(latest(group)=="S02E04");
    auto unobserved = releases;
    auto secondPart = unobserved.at(1).toObject();
    secondPart["role"]="cour";
    unobserved[1]=secondPart;
    const auto renumbered = editCard(group,{{"parts",unobserved},{"partsReviewed",true}});
    check(latest(renumbered).isEmpty() && position(renumbered)=="S02E03");
    auto incomplete = current["parts"].toArray();
    incomplete[1] = releases.at(1);
    group["parts"]=incomplete;
    check(latest(group)=="S02E04");
    incomplete[2]=Card{{"id","40"},{"role","season"},{"released",1},{"total",12},{"watched",0}};
    group["parts"]=incomplete;
    group["partsReviewed"]=true;
    check(latest(group)=="S03E01");
    incomplete[2]=Card{{"id","40"},{"role","cour"},{"released",1},{"total",12},{"watched",0}};
    group["parts"]=incomplete;
    group.remove("latest");
    check(latest(group).isEmpty());
    check(compareAccount({Record{group,{}}},{entry}).first().description.contains("warning"));
    incomplete[2]=Card{{"id","40"},{"role","extra"},{"released",1},{"total",1},{"watched",0}};
    group["parts"]=incomplete;
    check(latest(group)=="S01E12");
    check(compareAccount({Record{group,{}}},{entry}).first().description.contains("warning"));
    group["parts"]=QJsonArray{releases.first()};
    group["latest"]="S1E2";
    observations=QJsonArray{Card{{"id",20},{"type","ANIME"},{"status","NOT_YET_RELEASED"},{"episodes",13}}};
    check(latest(applyMetadata(group,response())).isEmpty());
    const auto untracked = editCard(refreshed,{{"parts",refreshed["parts"]},{"trackParts",false}});
    check(position(untracked)==position(refreshed) && latest(untracked)==latest(refreshed));
    check(metadataRequest(refreshed,{}).url.host()=="graphql.anilist.co");
    const auto bytes = QJsonDocument(media).toJson();
    auto cancel = std::make_shared<std::atomic_bool>(true);
    const auto stopped = commitRefresh(store,existing,bytes,cancel);
    check(!stopped.checked && stopped.saved.isEmpty());
    cancel->store(false);
    const auto stale = commitRefresh(store,{first},bytes,cancel);
    check(stale.checked==1 && stale.saved.isEmpty() && stale.failures.size()==1);
    check(stale.failures.first().contains("changed on disk"));
    check(store.load(errors).first().revision==existing.first().revision);

    QList<Record> requests(18,existing.first());
    const auto batches = releaseBatches(requests);
    check(batches.size()==2 && batches.at(0).size()==16 && batches.at(1).size()==2);
    check(!batchRequest(batches.at(0),{}).body.isEmpty());
    const Card series{{"kind","series"},{"tmdb","32"}};
    rejects([&]{metadataRequest(series,{});});
    const auto tmdb = QJsonDocument::fromJson(R"({"id":32,"seasons":[{"season_number":1,"episode_count":8}],
        "last_episode_to_air":{"season_number":1,"episode_number":7}})").object();
    check(latest(applyMetadata(series,tmdb))=="S1E7");
    check(parseEpisode("s 01 e 02")==parseEpisode("1x2"));
    check(parseEpisode("S00E01") && !parseEpisode("S01") && !parseEpisode("S-1E2"));
    auto show = editCard({},{{"kind","series"},{"title","Pilot"},{"status","active"},{"progress","01x02"},
                            {"imdb","  https://m.imdb.com/title/TT1234567/?ref_=test#cast  "}});
    validate(show);
    check(show["imdb"]=="tt1234567" && position(show)=="S01E02" && canRefresh(show));
    check(CardQuery("https://www.imdb.com/title/tt1234567/plotsummary").matches(show));
    check(advance(show) && position(show)=="S01E03");
    setProgress(show,"S00E01");
    check(position(show)=="S00E01" && !advance(show));
    show["seasons"]=Card{{"0",1},{"1",8},{"2",10}};
    check(advance(show) && position(show)=="S01E01");
    setProgress(show,"S01E08");
    check(advance(show) && position(show)=="S02E01");
    auto unknown = show;
    unknown.remove("seasons");
    check(!retreat(unknown) && position(unknown)=="S02E01");
    check(retreat(show) && position(show)=="S01E08");
    check(advance(show));
    setProgress(show,"s01e02",true);
    check(advance(show,true) && show["repeat"]=="S01E03");
    check(retreat(show,true) && show["repeat"]=="S01E02" && position(show)=="S02E01");
    for (auto invalid : {"https://imdb.com.invalid/title/tt1234567","https://badimdb.com/title/tt1234567",
                         "https://user@imdb.com/title/tt1234567","https://imdb.com/name/tt1234567",
                         "https://imdb.com/title/tt1234567extra","file://imdb.com/title/tt1234567"})
        rejects([&]{editCard(show,{{"imdb",invalid}});});
    check(providerId("anilist","anilist.co/anime/123/Example","anime")=="123");
    const auto animeLink = editCard({},{{"kind","anime"},{"links",QJsonArray{"https://anilist.co/anime/123/Example"}}});
    check(canRefresh(animeLink) && addresses(animeLink).size()==1 && CardQuery("anilist:123").matches(animeLink));
    check(providerId("tmdb","https://themoviedb.org/tv/32-title?lang=en","series")=="32");
    check(providerId("tmdb","https://themoviedb.org/movie/32-title","series").isEmpty());
    auto linkedShow = editCard(show,{{"imdb",""},{"links",QJsonArray{"https://imdb.com/title/tt1234567/"}}});
    check(!linkedShow.contains("imdb") && CardQuery("imdb:tt1234567").matches(linkedShow));
    const auto find = metadataRequest(linkedShow,"sample-key");
    check(find.lookup && find.url.path()=="/3/find/tt1234567" && find.url.query().contains("external_source=imdb_id"));
    const Card match{{"id",32}};
    rejects([&]{resolveSeries(show,{{"movie_results",QJsonArray{match}}});});
    rejects([&]{resolveSeries(show,{{"tv_results",QJsonArray{match,match}}});});
    auto resolved = resolveSeries(show,{{"tv_results",QJsonArray{match}}});
    check(metadataRequest(resolved,"sample-key").url.path()=="/3/tv/32");
    check(!show.contains("tmdb"));
    resolved = applyMetadata(resolved,tmdb);
    check(latest(resolved)=="S01E07" && resolved["tmdb"]=="32");
    resolved["id"]="saved";
    const auto changed = editCard(resolved,{{"imdb","tt7654321"}});
    check(!changed.contains("tmdb") && !changed.contains("seasons") && latest(changed).isEmpty());
    const auto manual = editCard(resolved,{{"tmdb","tmdb.org/tv/84"},{"imdb","tt7654321"}});
    check(manual["tmdb"]=="84" && !manual.contains("tmdbFromImdb"));
    check(latest(applyMetadata(series,{{"id",32},{"seasons",QJsonArray{}},{"last_episode_to_air",QJsonValue::Null}})).isEmpty());
}
