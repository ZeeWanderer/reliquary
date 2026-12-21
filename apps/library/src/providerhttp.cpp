#include "media.h"
#include <QCache>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <algorithm>
#include <stdexcept>

namespace {
[[noreturn]] void fail(const QString &message) { throw std::runtime_error(message.toStdString()); }

bool allowed(const QUrl &url, bool image)
{
    const auto host = url.host();
    if (url.scheme() != "https" || !url.userInfo().isEmpty() || url.port(443) != 443)
        return false;
    return image ? host == "covers.openlibrary.org" || host == "archive.org" || host.endsWith(".archive.org")
                 : host == "openlibrary.org" || host == "api.crossref.org";
}

// No credentials, cookies, disk cache or arbitrary caller-specified URLs.
// Share a short-lived, size-bounded cache and pace requests across windows.
QByteArray fetch(QUrl url, std::stop_token stop, bool image, int max)
{
    struct Cached { QByteArray body; QElapsedTimer age; };
    static QCache<QUrl,Cached> cache(32 * 1024 * 1024);
    static std::mutex mutex;
    static std::condition_variable_any pacing;
    static QElapsedTimer last;
    const auto key = url;
    std::unique_lock lock(mutex);
    for (;;) {
        if (stop.stop_requested()) fail("Lookup cancelled.");
        if (auto *entry = cache.object(key); entry && entry->age.elapsed() < 600000)
            return entry->body;
        const auto delay = last.isValid() ? 1050 - last.elapsed() : 0;
        if (delay <= 0) break;
        // Release the cache lock while pacing. An abandoned selection
        // must not spend a provider request or delay a cache hit.
        pacing.wait_for(lock,stop,std::chrono::milliseconds(delay),[] { return false; });
    }
    last.start();
    lock.unlock();

    QNetworkAccessManager manager;
    QElapsedTimer elapsed;
    elapsed.start();
    for (int redirects = 0; redirects <= 4; ++redirects) {
        if (stop.stop_requested()) fail("Lookup cancelled.");
        if (!allowed(url,image)) fail("Unexpected provider redirect.");
        QNetworkRequest request(url);
        request.setRawHeader("User-Agent","Library/0.1 (personal desktop catalog)");
        request.setRawHeader("Accept",image ? "image/jpeg, image/png" : "application/json");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
        auto *reply = manager.get(request);
        const std::stop_callback cancel(stop,[reply] {
            QMetaObject::invokeMethod(reply,[reply] {
                if (reply->isRunning()) reply->abort();
            },Qt::QueuedConnection);
        });
        reply->setReadBufferSize(128 * 1024);
        QEventLoop loop;
        QByteArray body;
        QObject::connect(reply,&QNetworkReply::readyRead,&loop,[&] {
            body += reply->readAll();
            if (body.size() > max) reply->abort();
        });
        QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
        QTimer::singleShot(std::max(1,12000 - int(elapsed.elapsed())),&loop,&QEventLoop::quit);
        if (!reply->isFinished()) loop.exec();
        if (stop.stop_requested()) fail("Lookup cancelled.");
        if (body.size() > max) fail("Provider response is too large.");
        if (!reply->isFinished()) {
            reply->abort();
            fail("The provider timed out. Try again later.");
        }
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 429) fail("Provider rate limit reached. Try again later.");
        if (status == 404) fail("No matching record or cover was found.");
        if (reply->error() != QNetworkReply::NoError) fail("Lookup failed. " + reply->errorString());
        if (status >= 300 && status < 400) {
            url = url.resolved(reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl());
            continue;
        }
        body += reply->readAll();
        if (status != 200 || body.isEmpty() || body.size() > max) fail("Invalid provider response.");
        lock.lock();
        auto *entry = new Cached{body,{}};
        entry->age.start();
        cache.insert(key,entry,body.size());
        return body;
    }
    fail("Too many redirects from the provider.");
}
}

const ProviderHttp *libraryProviderHttpV1()
{
    static constexpr ProviderHttp http{fetch};
    return &http;
}
