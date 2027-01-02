#pragma once
#include <stop_token>
#include <QByteArray>
#include <QJsonObject>
#include <QUrl>

class QNetworkAccessManager;

// Keep Qt Network out of the stdio executable. Change the entry point version
// if its signature changes so older sessions can reject an incompatible module.
using TrackerFetch = QJsonObject (*)(QNetworkAccessManager *, const QUrl &, const QByteArray &, std::stop_token);
extern "C" Q_DECL_EXPORT TrackerFetch trackerHttpV2();
