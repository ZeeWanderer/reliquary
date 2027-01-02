module;
#include <QImage>
#include <QString>
#include <algorithm>
#include <atomic>
module library.rendering;
import library.epub;

namespace {
struct Resolution {
    const ReadingIndex &index;
    PageLayout layout;
    ReaderRenderer::Pages &pages;
    int total, resume=0;
    QString cursor;
};

// A full-height SVG can leave a blank leaf on either side of the
// illustration. Inspect only that bounded case, and only when the DOM
// identified one image. Coordinates on the image are local to that image.
int platePage(ReaderRenderer &worker, Resolution &batch, int first, int count, const std::atomic_bool &stop)
{
    if (count == 1) return first;
    if (count > 3) return 0;
    QList<int> candidates;
    for (int page = first; page < first+count; ++page) {
        if (!batch.index.pages[page-1].isEmpty()) return 0;
        candidates << page;
    }
    auto pages = worker.paint(candidates,batch.layout,stop);
    if (pages.size() != count) return 0;
    int found = 0;
    for (auto it = pages.cbegin(); it != pages.cend(); ++it) {
        const auto &image = it.value();
        // Premultiplied RGBA is entirely zero on an untouched page.
        const auto pixels = image.constBits();
        if (std::any_of(pixels,pixels+image.sizeInBytes(),[](uchar b) { return b != 0; })) {
            if (found) return 0;
            found = it.key();
        }
    }
    if (found) batch.pages = std::move(pages);
    return found;
}

int resolveAnchor(const TextAnchor &anchor, ReaderRenderer &worker, Resolution &result, const std::atomic_bool &stop)
{
    if (anchor.section <= 0) return 0;
    const auto &index = result.index;
    const auto range = index.sectionText(anchor.section);
    if (anchor.before.isEmpty() && anchor.after.isEmpty()) {
        if (anchor.section > index.spinePages.size()) return 0;
        const int first = index.spinePages[anchor.section-1];
        const int count = index.spinePages.value(anchor.section,result.total+1)-first;
        if (anchor.singleImage)
            return range.isEmpty() ? platePage(worker,result,first,count,stop) : 0;
        return first + std::min(count-1,qRound(anchor.vertical*count/100));
    }
    const int pos = anchor.resolve(range);
    if (pos < 0 || range.isEmpty()) return 0;
    const int cursor = int(range.data()-index.text.constData()) + std::min(pos,int(range.size())-1);
    const int page = index.pageFor(cursor);
    result.cursor = index.location(page,cursor-index.starts[page-1]);
    return page;
}

}

ResumePoint resolvePosition(ReaderRenderer &worker,const QString &path,const Publication &book,
    const QList<ReadingPosition> &positions,const ReadingIndex &index,PageLayout layout,
    ReaderRenderer::Pages &pages,const std::atomic_bool &stop,bool verify)
{
    Resolution result{index,layout,pages,index.count()};
    TextAnchor anchor;
    bool compatible=true;
    for (int i = 0; i < positions.size() && !stop; ++i) {
        const auto &saved = positions[i];
        const bool portable = saved.locator.startsWith("epubcfi(");
        if (portable) {
            anchor = savedAnchor(path,book,saved,compatible);
            result.resume = resolveAnchor(anchor,worker,result,stop);
            // Bookmarks and notes keep the original cursor as their
            // key. A different fallback page after reflow alone must
            // not give the same passage a different identity.
            if (result.resume && !result.cursor.isEmpty() && compatible
                && result.cursor.section(':',0,4) == saved.fallback.section(':',0,4)
                && result.cursor.section(':',6) == saved.fallback.section(':',6))
                result.cursor = saved.fallback;
            if (!result.resume && compatible && !saved.fallback.isEmpty()
                && saved.fallback.section(':',1,1).toInt() == anchor.section)
                result.resume = result.index.pageAt(saved.fallback,&result.cursor,true);
        } else {
            result.resume = result.index.pageAt(saved.locator,&result.cursor,verify);
        }
        if (result.resume > 0 && result.resume <= result.total) {
            return {result.resume,i,result.cursor};
        }
        result.resume = 0;
        result.cursor.clear();
    }
    return {};
}
