#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantList>
#include <algorithm>
#include <atomic>
#include <cstdio>

import library.catalog;
import library.epub;
import library.rendering;

namespace {
QJsonObject resolve(const QString &folder, const QString &library, const QString &file)
{
    Catalog db(folder,Catalog::Access::ReadOnly,library);
    const auto path=db.filePath(file);
    if (path.isEmpty()) return {{"state","file unavailable"}};
    const auto format=QFileInfo(path).suffix().toLower();
    const bool fixed=pageDocument(path);
    const bool epub=format=="epub";
    if (!fixed && !epub && format!="fb2" && format!="mobi")
        return {{"state","external reader"}};
    auto positions=db.readingPositions(file);
    Publication book;
    if (epub) {
        book=readEpub(path,false,true);
        includeEpubPositions(positions,path,book);
    }
    if (positions.isEmpty()) return {{"state","no saved position"}};
    std::atomic_bool stop=false;
    ReaderRenderer renderer;
    PageLayout layout;
    layout.pageOnly=fixed;
    layout.fixed=fixed || book.fixedLayout;
    auto index=renderer.open(path,layout,book.spine,stop,{},{});
    ResumePoint location;
    if (fixed) {
        QFile source(path);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!source.open(QIODevice::ReadOnly) || !hash.addData(&source))
            return {{"state","cannot verify edition"}};
        index.edition=QString::fromLatin1(hash.result().toHex());
        location={index.pageAt(positions.first().locator),0,{}};
    } else {
        ReaderRenderer::Pages pages;
        location=resolvePosition(renderer,path,book,positions,index,layout,pages,stop,epub);
    }
    if (!location.page) return {{"state","unresolved mark"},{"candidates",positions.size()}};
    const auto &mark=positions.at(location.choice);
    QJsonObject result{{"state","verified"},{"source",mark.source},{"observed_at",mark.timestamp}};
    if (location.choice) result["fallback"]="A newer mark could not be resolved.";
    if (fixed) {
        result["page"]=location.page;
        result["pages"]=index.pageCount;
        result["page_fraction"]=double(location.page)/index.pageCount;
    } else {
        const int section=std::upper_bound(index.spinePages.begin(),index.spinePages.end(),location.page)-index.spinePages.begin();
        if (section>0) {
            result["section"]=section;
            result["sections"]=index.spinePages.size();
        }
        int nearest=0;
        for (const auto &entry:index.contents) {
            const auto heading=entry.toMap();
            const auto page=heading.value("page").toInt();
            if (page>0 && page>=nearest && page<=location.page) {
                result["heading"]=heading.value("label").toString();
                nearest=page;
            }
        }
    }
    return result;
}
}

int main(int argc,char **argv)
{
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if (args.size()!=4) return 2;
    try {
        const auto bytes=QJsonDocument(resolve(args[1],args[2],args[3])).toJson(QJsonDocument::Compact);
        return std::fwrite(bytes.constData(),1,bytes.size(),stdout)==size_t(bytes.size()) ? 0 : 1;
    } catch (const std::exception &) {
        return 1;
    }
}
