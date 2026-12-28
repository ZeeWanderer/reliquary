#include "reader.h"

#include <QClipboard>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QPromise>
#include <QScopeGuard>
#include <stop_token>
#include <algorithm>
#include <limits>

import reliquary.jobs;
namespace jobs = reliquary::jobs;

namespace {
// Keep one highlight per contiguous run. PDF lines and columns need
// separate boxes even when they belong to the same selection.
QVariantList regions(const PrintedText &page, int start, int end)
{
    QVariantList result;
    QRectF run;
    for (int i=start; i<end; ++i) {
        const auto box = page.boxes.at(i);
        if (!run.isEmpty() && (!box.isValid() ||
            !run.adjusted(-box.height(),0,box.height(),0).intersects(box))) {
            result << run;
            run = {};
        }
        if (box.isValid()) run |= box;
    }
    if (!run.isEmpty()) result << run;
    return result;
}

int closest(const PrintedText &page, QPointF at)
{
    qreal distance = std::numeric_limits<qreal>::max();
    int nearest = -1;
    for (qsizetype i=0; i<page.boxes.size(); ++i) {
        const auto box = page.boxes.at(i);
        if (!box.isValid()) continue;
        const auto delta = at-box.center();
        const auto d = QPointF::dotProduct(delta,delta);
        if (distance > d) {
            distance = d;
            nearest = i;
        }
    }
    return nearest;
}

struct Selection {
    QString text, message;
    QVariantList boxes;
};
}

int ReaderDocument::pageNumber(const QString &label) const
{
    const auto value = label.trimmed();
    const int number = value.toInt();
    if (number > 0 && number <= total) return number;
    return index.labels.key(value,0);
}

void ReaderDocument::setStatus(QString value)
{
    status = std::move(value);
    emit searchStatusChanged();
}

void ReaderDocument::searchPdf(const QString &term)
{
    if (finding) *finding = true;
    jobs::cancel(this,"library.reader.pdf.search");
    const QString needle = term.simplified();
    if (needle.isEmpty() || !path.endsWith(".pdf",Qt::CaseInsensitive)) {
        setStatus({});
        emit found({});
        return;
    }
    finding = std::make_shared<std::atomic_bool>(false);
    setStatus("Searching…");
    // This process exists only for an explicit search. Cancellation closes
    // its pipe without interrupting a visible page render or loading a
    // document's entire text into memory.
    auto *job = new QFutureWatcher<QVariantList>(this);
    connect(job,&QFutureWatcher<QVariantList>::resultReadyAt,this,[this,job,stop=finding](int i) {
        if (*stop) return;
        auto results = job->resultAt(i);
        const auto message = results.takeLast().toString();
        setStatus(message);
        emit found(results);
    });
    connect(job,&QFutureWatcher<QVariantList>::finished,job,&QObject::deleteLater);
    auto promise = std::make_shared<QPromise<QVariantList>>();
    job->setFuture(promise->future());
    const auto scan = [file=path,count=total,needle,stop=finding,promise] {
        QVariantList results;
        auto publish = [&](const QString &message) {
            auto payload = results;
            payload << message;
            promise->addResult(std::move(payload));
        };
        bool hasText = false;
        int sent = 0;
        try {
            ReaderProcess process(file);
            for (int page=1; page<=count && !*stop; ++page) {
                auto data = process.text(page,*stop);
                auto &text = data.text;
                hasText |= !text.trimmed().isEmpty();
                text.replace('\n',' ');
                int at = 0;
                while (!*stop && (at = text.indexOf(needle,at,Qt::CaseInsensitive)) >= 0) {
                    const int end = at+needle.size();
                    const auto boxes = regions(data,at,end);
                    if (!boxes.isEmpty()) {
                        const auto context = data.canCopy ? text.mid(std::max(0,at-35),needle.size()+70).simplified()
                                                          : QString("Page %1").arg(page);
                        results << QVariantMap{{"page",page},{"label",context},{"boxes",boxes}};
                    }
                    at = end;
                    if (results.size() >= 500) return publish("Showing the first 500 matches");
                }
                if (results.size() > sent && (!sent || results.size() >= sent+32)) {
                    sent = results.size();
                    publish(QString("Searching… %1 matches").arg(sent));
                }
            }
            if (!*stop) publish(!hasText ? QString("No searchable text in this PDF") :
                results.isEmpty() ? QString("No matches") : QString("%1 match%2").arg(results.size()).arg(results.size()==1 ? "" : "es"));
        } catch (const std::exception &) {
            if (!*stop) publish("Could not search the entire PDF");
        }
    };
    if (!jobs::submit(this,"library.reader.pdf.search",jobs::Lane::Io,jobs::Priority::Visible,
            [scan,promise,stop=finding](std::stop_token token) -> jobs::Delivery {
                promise->start();
                const auto finish = qScopeGuard([&] { promise->finish(); });
                const std::stop_callback cancel(token,[stop] { *stop = true; });
                if (!*stop) scan();
                return {};
            })) {
        setStatus("The reader is busy. Try searching again in a moment.");
        emit found({});
    }
}

void ReaderDocument::selectText(int page, QPointF from, QPointF to)
{
    jobs::cancel(this,"library.reader.pdf.selection");
    selection.clear();
    if (page < 1 || page > total || !path.endsWith(".pdf",Qt::CaseInsensitive)) return;
    const auto deliver = [this,page](const Selection &result) {
        selection = result.text;
        emit selectedText(page,result.boxes,result.message);
    };
    const auto select = [file=path,page,from,to](const std::atomic_bool &stop) -> Selection {
        try {
            const auto text = ReaderProcess(file).text(page,stop);
            if (!text.canCopy) return {{}, "Copying is disabled in this PDF", {}};
            int first = closest(text,from), last = closest(text,to);
            if (first < 0 || last < 0) return {{}, "No selectable text on this page", {}};
            if (first > last) std::swap(first,last);
            while (first && text.text[first].isLowSurrogate()) --first;
            if (text.text[last].isHighSurrogate() && last+1 < text.text.size()) ++last;
            return {text.text.mid(first,last-first+1), "Press Ctrl+C to copy", regions(text,first,last+1)};
        } catch (const std::exception &) {
            return {{}, "Could not select text", {}};
        }
    };
    if (!jobs::submit(this,"library.reader.pdf.selection",jobs::Lane::Io,jobs::Priority::Foreground,
            [select,deliver](std::stop_token token) {
                std::atomic_bool stopped = false;
                const std::stop_callback cancel(token,[&stopped] { stopped = true; });
                return [deliver,result=select(stopped)] { deliver(result); };
            }))
        deliver({{},"The reader is busy. Try selecting again in a moment.",{}});
}

void ReaderDocument::copySelection()
{
    if (!selection.isEmpty()) QGuiApplication::clipboard()->setText(selection);
}
