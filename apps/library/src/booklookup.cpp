#include "booklookup.h"

import library.booksources;
import reliquary.jobs;

namespace jobs = reliquary::jobs;

void BookLookup::cancel()
{
    ++serial;
    jobs::cancel(this,"library.lookup");
    running = false;
    message.clear();
    candidate = {};
    emit changed();
}

void BookLookup::clear()
{
    cancel();
    draft = {};
}

void BookLookup::run(std::function<Reply(std::stop_token)> job, bool local)
{
    const auto current = ++serial;
    message.clear();
    running = true;
    candidate = {};
    emit changed();
    if (serial != current) return;
    const auto deliver = [this,current,local](const Reply &reply,const QString &thumbnail) {
        if (serial != current) return;
        running = false;
        message = reply.error;
        emit changed();
        if (serial != current || !message.isEmpty()) return;
        if (!reply.page.isEmpty()) return emit results(reply.page);
        candidate = reply.image;
        if (local) choose();
        emit artwork(candidate.key(),thumbnail,local);
    };
    const bool accepted = jobs::submit(this,"library.lookup",jobs::Lane::Io,jobs::Priority::Foreground,
        [job=std::move(job),deliver](std::stop_token stop) -> jobs::Delivery {
            if (stop.stop_requested()) return {};
            Reply reply;
            QString thumbnail;
            try {
                reply = job(stop);
                if (reply.page.isEmpty())
                    thumbnail = "data:image/png;base64," + QString::fromLatin1(reply.image.thumbnail().toBase64());
            } catch (const std::exception &error) { reply.error = QString::fromUtf8(error.what()); }
            return [deliver,reply,thumbnail] { deliver(reply,thumbnail); };
        });
    if (!accepted) deliver({{},{},"The library is busy. Try the lookup again."},{});
}

void BookLookup::local(const QUrl &file)
{
    run([file](std::stop_token) { return Reply{{},CoverImage::fromFile(file.toLocalFile()),{}}; },true);
}

void BookLookup::preview(int id)
{
    run([id](std::stop_token stop) { return Reply{{},BookSources::cover(id,stop),{}}; });
}

void BookLookup::search(const QString &provider, const QString &query, int offset)
{
    run([=](std::stop_token stop) { return Reply{BookSources::search(provider,query,offset,stop).toVariantMap(),{},{}}; });
}
