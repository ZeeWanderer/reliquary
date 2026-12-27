#include "reader.h"

#include <QClipboard>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <limits>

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
    job->setFuture(QtConcurrent::run([file=path,count=total,needle,stop=finding](QPromise<QVariantList> &promise) {
        QVariantList results;
        auto publish = [&](const QString &message) {
            auto payload = results;
            payload << message;
            promise.addResult(std::move(payload));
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
    }));
}

void ReaderDocument::selectText(int page, QPointF from, QPointF to)
{
    if (selecting) *selecting = true;
    selection.clear();
    if (page < 1 || page > total || !path.endsWith(".pdf",Qt::CaseInsensitive)) return;
    selecting = std::make_shared<std::atomic_bool>(false);
    auto *job = new QFutureWatcher<Selection>(this);
    connect(job,&QFutureWatcher<Selection>::finished,this,[this,job,stop=selecting,page] {
        job->deleteLater();
        if (*stop) return;
        const auto result = job->result();
        selection = result.text;
        emit selectedText(page,result.boxes,result.message);
    });
    job->setFuture(QtConcurrent::run([file=path,page,from,to,stop=selecting]() -> Selection {
        try {
            const auto text = ReaderProcess(file).text(page,*stop);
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
    }));
}

void ReaderDocument::copySelection()
{
    if (!selection.isEmpty()) QGuiApplication::clipboard()->setText(selection);
}
