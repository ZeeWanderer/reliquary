module;
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>
#include <stdexcept>
#ifdef __GLIBC__
#include <malloc.h>
#include <poll.h>
#endif

module reliquary.stdio;
import :protocol_p;

namespace reliquary::mcp {
namespace {
struct Session {
    const Server &server;
    bool initialized = false, ready = false, structured = false;
    bool trimPending = false;

    Object receive(const Object &request)
    {
        if (!validRequest(request)) return error(QJsonValue::Null, -32600, "Invalid request");
        const auto id = request["id"];
        const auto method = request["method"].toString();
        const auto params = request["params"].toObject();
        if (id.isUndefined()) {
            if (method == "notifications/initialized" && initialized) ready = true;
            return {};
        }
        if (request.contains("params") && !request["params"].isObject())
            return error(id, -32602, "Use named parameters");
        if (method == "initialize" && !initialized) {
            const auto requested = params["protocolVersion"].toString();
            if (requested.isEmpty()) return error(id, -32602, "Supply protocolVersion");
            const auto version = negotiate(requested);
            structured = version >= "2025-06-18";
            initialized = true;
            return success(id, {{"protocolVersion", version},
                                {"capabilities", Object{{"tools", Object{}}}},
                                {"serverInfo", Object{{"name", server.name}, {"version", "0.1.0"}}},
                                {"instructions", server.instructions}});
        }
        if (method == "ping") return success(id, {});
        if (!ready) return error(id, -32002, "Initialize the session first");
        if (method == "resources/list") return success(id, {{"resources", Array{}}});
        if (method == "resources/templates/list") return success(id, {{"resourceTemplates", Array{}}});
        if (method == "tools/list") {
            if (params.contains("cursor") && !params["cursor"].isNull())
                return error(id, -32602, "Tool list has no further pages");
            return success(id, {{"tools", server.list()}});
        }
        if (method != "tools/call") return error(id, -32601, "Method not found");
        if (!params["name"].isString() || (params.contains("arguments") && !params["arguments"].isObject()))
            return error(id, -32602, "Expected tool name and object arguments");
        trimPending = true;
        try {
            const auto reply = server.call(params["name"].toString(), params["arguments"].toObject());
            return success(id, toolResult(reply.data, reply.png, reply.failed, structured));
        } catch (const std::invalid_argument &e) {
            return error(id, -32602, QString::fromUtf8(e.what()));
        } catch (const std::exception &e) {
            const auto text = QString::fromUtf8(e.what()).left(1024);
            return success(id, {{"isError", true}, {"content", Array{Object{{"type", "text"}, {"text", text}}}}});
        }
    }
};
}

int serve(const Server &server)
{
    Session session{server};
    QFile input, output;
    // Buffer only through QFile so queued messages are visible to bytesAvailable.
    if (!input.open(fileno(stdin), QIODevice::ReadOnly) || !output.open(stdout, QIODevice::WriteOnly))
        return 1;
    while (true) {
#ifdef __GLIBC__
        // Keep allocations for a burst. An idle pipe releases free pages once,
        // without expiring the session or delaying incoming requests and EOF.
        if (session.trimPending && !input.bytesAvailable()) {
            pollfd next{input.handle(), POLLIN, 0};
            if (poll(&next, 1, 250) == 0) {
                malloc_trim(0);
                session.trimPending = false;
            }
        }
#endif
        auto line = input.readLine(server.maxLine + 2);
        if (line.isEmpty()) return input.error() == QFile::NoError ? 0 : 1;
        Object response;
        if (line.size() > server.maxLine) {
            while (!line.isEmpty() && !line.endsWith('\n'))
                line = input.readLine(server.maxLine + 2);
            response = error(QJsonValue::Null, -32600, "Message too large");
        } else {
            const auto doc = QJsonDocument::fromJson(line);
            response = doc.isNull() ? error(QJsonValue::Null, -32700, "Invalid JSON") : session.receive(doc.object());
        }
        if (response.isEmpty()) continue;
        const auto bytes = QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n';
        if (output.write(bytes) != bytes.size() || !output.flush()) return 1;
    }
}
}
