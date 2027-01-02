#include "http.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <memory>
#include <stdexcept>

namespace {
// One bounded provider request per call. Never accept a URL or credential
// from tool arguments or return a request URL in an error.
QJsonObject fetch(QNetworkAccessManager *network, const QUrl &url, const QByteArray &body, std::stop_token stop)
{
    static QElapsedTimer anilist, tmdb;
    const bool series = body.isEmpty();
    auto &last = series ? tmdb : anilist;
    const int interval = series ? 250 : 2100;
    while (last.isValid() && last.elapsed()<interval && !stop.stop_requested())
        QThread::msleep(25);
    if (stop.stop_requested()) throw std::runtime_error("Cancelled.");
    last.start();
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    if (!network) {
        static auto *session = new QNetworkAccessManager(QCoreApplication::instance());
        network = session;
    }
    // The stdio loop blocks outside Qt's event loop between calls. Release
    // the reply on return instead of queueing it for a future request.
    const std::unique_ptr<QNetworkReply> response(
        series ? network->get(request) : network->post(request, body));
    auto *reply = response.get();
    QEventLoop wait;
    QObject::connect(reply, &QNetworkReply::finished, &wait, &QEventLoop::quit);
    QTimer::singleShot(20000, reply, &QNetworkReply::abort);
    std::stop_callback cancel(stop,[reply] {
        QMetaObject::invokeMethod(reply,&QNetworkReply::abort,Qt::QueuedConnection);
    });
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > 4 * 1024 * 1024) reply->abort();
    });
    if (!reply->isFinished()) wait.exec();
    if (reply->error() != QNetworkReply::NoError) {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (series && (status == 401 || status == 403))
            throw std::runtime_error("TMDB rejected the key. Check Tracker Settings.");
        throw std::runtime_error(QString("Provider unavailable (HTTP %1). No changes saved.").arg(status).toStdString());
    }
    return QJsonDocument::fromJson(reply->readAll()).object();
}
}

TrackerFetch trackerHttpV2()
{
    return fetch;
}
