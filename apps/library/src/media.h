#pragma once

#include <QByteArray>
#include <QSize>
#include <QString>
#include <QUrl>
#include <stop_token>

// The desktop links these services directly. The MCP loads each implementation
// on first use. Bump the corresponding factory version if its ABI changes.
struct CoverCodec {
    QByteArray (*preview)(QByteArray bytes, bool jpeg, QSize &size);
    QByteArray (*optimize)(const QByteArray &bytes, bool jpeg, int maxEdge, int quality);
    QByteArray (*convert)(const QByteArray &bytes, const QString &format);
};

struct ProviderHttp {
    QByteArray (*fetch)(QUrl url, std::stop_token stop, bool image, int maxBytes);
};

extern "C" Q_DECL_EXPORT const CoverCodec *libraryCoverCodecV1();
extern "C" Q_DECL_EXPORT const ProviderHttp *libraryProviderHttpV1();
