module;
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <cmath>

module reliquary.stdio:protocol_p;

namespace reliquary::mcp {
using Object = QJsonObject;
using Array = QJsonArray;

Object error(QJsonValue id, int code, const QString &message)
{
    return {{"jsonrpc", "2.0"}, {"id", id}, {"error", Object{{"code", code}, {"message", message}}}};
}

Object success(QJsonValue id, const Object &result)
{
    return {{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
}

bool validRequest(const Object &request)
{
    const auto id = request["id"];
    return request["jsonrpc"] == "2.0" && !request["method"].toString().isEmpty() &&
        (id.isUndefined() || id.isString() || (id.isDouble() && std::trunc(id.toDouble()) == id.toDouble()));
}

QString negotiate(QString requested)
{
    const QStringList versions{"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};
    return versions.contains(requested) ? requested : versions.first();
}

Object toolResult(const Object &data, const QByteArray &png, bool failed, bool structured)
{
    Object result;
    if (structured) result["structuredContent"] = data;
    if (failed) result["isError"] = true;
    const auto text = QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
    Array content{Object{{"type", "text"}, {"text", text}}};
    if (!png.isEmpty())
        content.append(Object{{"type", "image"}, {"mimeType", "image/png"},
                              {"data", QString::fromLatin1(png.toBase64())}});
    result["content"] = content;
    return result;
}
}
