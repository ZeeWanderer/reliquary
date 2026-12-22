#include "account.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <stdexcept>
import tracker.comparison;
import tracker.domain;
import tracker.providers;

void Account::cancel()
{
    delay.stop();
    if (pending) {
        pending->disconnect(this);
        pending->abort();
        pending->deleteLater();
        pending.clear();
    }
    active = false;
    failure = false;
    rows = {};
    message.clear();
    emit changed();
}

void Account::compareUser(QString name)
{
    cancel();
    username = name.trimmed();
    if (username.isEmpty()) return finish("Enter your AniList username.");
    page = 1;
    anime = true;
    active = true;
    fetch();
}

void Account::compareFile(QUrl url)
{
    cancel();
    QFile file(url.toLocalFile());
    if (!url.isLocalFile() || !file.open(QIODevice::ReadOnly)) return finish("Cannot open this file.");
    try {
        rows = tracker::parseExport(QJsonDocument::fromJson(file.readAll()).object());
        username.clear();
        page = 1;
        active = true;
        if (rows.isEmpty()) return finish();
        fetch();
    } catch (const std::exception &e) { finish(e.what()); }
}

void Account::fetch()
{
    QByteArray body;
    if (username.isEmpty()) {
        const int offset = (page-1)*50;
        QJsonArray ids;
        for (int i=offset; i<rows.size() && i<offset+50; ++i) ids.append(rows[i].toObject()["mediaId"]);
        const auto query = "query($ids:[Int]) { Page(page:1,perPage:50) { media(id_in:$ids) {" + tracker::mediaFields + "} } }";
        body=QJsonDocument(QJsonObject{{"query",query},{"variables",QJsonObject{{"ids",ids}}}}).toJson();
        message = QString("Looking up %1 of %2 IDs…").arg(offset+ids.size()).arg(rows.size());
    } else {
        body=tracker::accountPage(username,anime,page).body;
        message = QString("Reading %1 list, page %2…").arg(anime?"anime":"manga").arg(page);
    }
    emit changed();
    QNetworkRequest request(QUrl("https://graphql.anilist.co"));
    request.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    request.setTransferTimeout(25000);
    if (!network) network = new QNetworkAccessManager(this);
    pending = network->post(request,body);
    connect(pending,&QNetworkReply::finished,this,[this] {
        auto *reply = pending.data();
        pending.clear();
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) return finish("AniList request failed. " + reply->errorString());
        const auto data = QJsonDocument::fromJson(reply->readAll()).object();
        if (!data["data"].isObject() || !data["errors"].toArray().isEmpty()) return finish("Incomplete AniList reply.");
        received(data["data"].toObject());
    });
}

void Account::received(const QJsonObject &data)
{
    if (username.isEmpty()) {
        const auto results = data["Page"].toObject()["media"].toArray();
        const int offset = (page-1)*50;
        for (int i=offset; i<rows.size() && i<offset+50; ++i) {
            auto row = rows.at(i).toObject();
            for (const auto media : results)
                if (media.toObject()["id"] == row["mediaId"]) row["media"]=media;
            if (!row.contains("media")) return finish("Missing media in AniList response.");
            rows[i]=row;
        }
        if (offset+50 >= rows.size()) return finish();
        ++page;
    } else {
        const auto collection = data["MediaListCollection"].toObject();
        try {
            for (const auto entry : tracker::accountEntries(collection,anime)) rows.append(entry);
        } catch (const std::exception &e) { return finish(e.what()); }
        if (collection["hasNextChunk"].toBool()) {
            if (page >= 1000) return finish("Pagination did not finish.");
            ++page;
        } else if (anime) {
            anime = false;
            page = 1;
        } else return finish();
    }
    delay.setSingleShot(true);
    connect(&delay,&QTimer::timeout,this,&Account::fetch,Qt::UniqueConnection);
    delay.start(2100);
}

void Account::finish(QString error)
{
    active = false;
    failure = !error.isEmpty();
    if (failure) rows = {};
    message = error.isEmpty() ? QString("%1 list entries read.").arg(rows.size()) : error;
    emit changed();
}
