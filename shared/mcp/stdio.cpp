module;
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <algorithm>
#include <cerrno>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <poll.h>
#include <stdexcept>
#include <stop_token>
#include <thread>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

module reliquary.stdio;
import :protocol_p;
import :render_p;
import reliquary.retrieval;

namespace reliquary::mcp {
namespace {
constexpr auto current="2026-07-28";
const Array versions{current,"2025-11-25","2025-06-18","2025-03-26","2024-11-05"};

struct Session {
    const Server &server;
    const bool agent;
    const Array tools;
    bool initialized=false, ready=false, structured=false;

    Object receive(const Object &request)
    {
        const auto id=request["id"];
        const auto method=request["method"].toString();
        const auto params=request["params"].toObject();
        const auto meta=params["_meta"].toObject();
        const auto protocol=meta.value("io.modelcontextprotocol/protocolVersion");
        const auto capabilities=meta.value("io.modelcontextprotocol/clientCapabilities");
        const auto client=meta.value("io.modelcontextprotocol/clientInfo");
        const bool modern=!protocol.isUndefined();
        const Object info{{"name",server.name},{"version","0.2.0"}};
        const auto ok=[&](Object data) {
            if (modern) {
                data["resultType"]="complete";
                if (method=="tools/list" || method=="server/discover") {
                    data["ttlMs"]=0;
                    data["cacheScope"]="private";
                }
            }
            return success(id,data);
        };
        const auto bad=[&](const QString &message) {return error(id,-32602,message);};
        if (id.isUndefined()) {
            if (method=="notifications/initialized" && initialized && !modern) ready=true;
            return {};
        }
        if ((request.contains("params") && !request["params"].isObject()) ||
            (params.contains("_meta") && !params["_meta"].isObject()))
            return bad("Use named parameters and object metadata.");
        if (modern && !protocol.isString()) return bad("Supply a string protocol version.");
        if (modern && protocol!=current) {
            auto response=error(id,-32022,"Unsupported protocol version");
            auto reason=response["error"].toObject();
            reason["data"]=Object{{"supported",versions},{"requested",protocol}};
            response["error"]=reason;
            return response;
        }
        if ((modern && !capabilities.isObject()) || (!modern && (!capabilities.isUndefined() || !client.isUndefined())))
            return bad("Include protocolVersion and clientCapabilities together in MCP request metadata.");
        if (!client.isUndefined() && (!client["name"].isString() || !client["version"].isString()))
            return bad("Expected clientInfo with name and version.");
        const Object caps{{"tools",Object{}}};
        const auto help=server.instructions+(agent ?
            " Use output=json only for typed data. Repeat identical arguments with cursor for the next page or result_cursor for more text." : "");
        if (modern && method=="server/discover")
            return ok({{"supportedVersions",versions},{"capabilities",caps},{"instructions",help},
                       {"_meta",Object{{"io.modelcontextprotocol/serverInfo",info}}}});
        if (!modern && method=="initialize" && !initialized) {
            const auto requested=params["protocolVersion"].toString();
            if (requested.isEmpty()) return bad("Supply protocolVersion");
            const auto version=negotiate(requested);
            structured=version>="2025-06-18";
            initialized=true;
            return ok({{"protocolVersion",version},{"capabilities",caps},{"serverInfo",info},{"instructions",help}});
        }
        if (method=="ping") return ok({});
        if (!modern && !ready) return error(id,-32002,"Initialize the session first");
        if (!modern && method=="resources/list") return ok({{"resources",Array{}}});
        if (!modern && method=="resources/templates/list") return ok({{"resourceTemplates",Array{}}});
        if (method=="tools/list") {
            if (params.contains("cursor") && !params["cursor"].isNull())
                return bad("Tool list has no further pages");
            return ok({{"tools",tools}});
        }
        if (method!="tools/call") return error(id,-32601,"Method not found");
        const auto name=params["name"].toString();
        if (name.isEmpty() || (params.contains("arguments") && !params["arguments"].isObject()))
            return bad("Expected tool name and object arguments");
        auto args=params["arguments"].toObject();
        try {
            bool machine=!agent,readOnly=false;
            const auto supplied=args;
            if (agent) {
                const auto it=std::find_if(tools.begin(),tools.end(),[&](const QJsonValue &tool){return tool["name"]==name;});
                if (it==tools.end()) return bad("Unknown or unavailable tool. Check tools/list in this mode.");
                readOnly=(*it).toObject().value("annotations")["readOnlyHint"].toBool();
                const auto format=args.take("output");
                if (!format.isUndefined() && format!="text" && format!="json")
                    throw std::runtime_error("Choose output=text or output=json.");
                machine=format=="json";
                if (args.contains("result_cursor")) {
                    const auto more=args.take("result_cursor").toString();
                    if (!readOnly || machine || more.isEmpty() || more.size()>4096)
                        throw std::runtime_error("Use result_cursor only to continue a text read.");
                }
            }
            checkCancelled();
            const auto reply=server.call(name,args);
            if (machine) return ok(toolResult(reply.data,reply.png,reply.failed,modern || structured));
            auto result=toolResult({},reply.png,reply.failed,false);
            auto content=result["content"].toArray();
            content[0]=Object{{"type","text"},{"text",presentation::render(server.name+"/"+name,supplied,reply.data,readOnly)}};
            result["content"]=content;
            return ok(result);
        } catch (const std::invalid_argument &e) {
            return bad(QString::fromUtf8(e.what()));
        } catch (const std::exception &e) {
            const auto message=QString::fromUtf8(e.what()).left(1024);
            return ok({{"isError",true},{"content",Array{Object{{"type","text"},{"text",message}}}}});
        }
    }
};

// Read and classify cancellations independently. Only the calling thread
// touches the application, its Qt objects, handshake state and stdout.
struct Request {
    Object data;
    Object failure;
    qsizetype size=0;
    std::stop_source stop;
};
using Pending=std::shared_ptr<Request>;
class Inbox {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Pending> queue;
    Pending running;
    qsizetype bytes=0;
    bool eof=false;
    int status=0;

    bool admit(const QByteArray &line,bool oversize,std::stop_token stop)
    {
        const auto doc=oversize ? QJsonDocument{} : QJsonDocument::fromJson(line);
        auto task=std::make_shared<Request>();
        auto &data=task->data;
        data=doc.object();
        const auto id=data.value("id");
        if (oversize) task->failure=error(QJsonValue::Null,-32600,"Message too large");
        else if (doc.isNull() || !QByteArrayView(line).isValidUtf8())
            task->failure=error(QJsonValue::Null,-32700,"Invalid JSON");
        else if (!validRequest(data))
            task->failure=error(QJsonValue::Null,-32600,"Invalid request");
        const auto matches=[](const Pending &other,const QJsonValue &key) {
            return other && !key.isUndefined() && other->failure.isEmpty() && other->data.value("id")==key;
        };
        std::unique_lock lock(mutex);
        if (task->failure.isEmpty() && id.isUndefined() && data["method"]=="notifications/cancelled") {
            const auto target=data.value("params")["requestId"];
            if (matches(running,target)) running->stop.request_stop();
            for (const auto &p:queue) if (matches(p,target)) p->stop.request_stop();
            return true;
        }
        if (matches(running,id) || std::ranges::any_of(queue,[&](const auto &p){return matches(p,id);}))
            task->failure=error(QJsonValue::Null,-32600,"Duplicate outstanding request ID");
        while (queue.size()>=32 || bytes+line.size()>4*1024*1024) {
            if (stop.stop_requested()) return false;
            changed.wait_for(lock,std::chrono::milliseconds(100));
        }
        task->size=line.size();
        bytes+=task->size;
        queue.push_back(std::move(task));
        changed.notify_one();
        return true;
    }

public:
    void read(int maximum,std::stop_token stop)
    {
        QByteArray line;
        bool oversized=false;
        char chunk[16384];
        pollfd pipe{STDIN_FILENO,POLLIN,0};
        while (!stop.stop_requested()) {
            const auto ready=poll(&pipe,1,250);
            if (!ready || (ready<0 && errno==EINTR)) continue;
            const auto n=ready<0 ? -1 : ::read(pipe.fd,chunk,sizeof(chunk));
            if (n<0 && errno==EINTR) continue;
            if (n<=0) {
                if (n<0) status=1;
                else if (!line.isEmpty() || oversized) admit(line,oversized,stop);
                break;
            }
            for (int i=0;i<n;++i) {
                if (chunk[i]=='\n') {
                    if (!admit(line,oversized,stop)) return;
                    line.clear();
                    oversized=false;
                } else if (line.size()>=maximum) oversized=true;
                else line.append(chunk[i]);
            }
        }
        std::lock_guard lock(mutex);
        eof=true;
        changed.notify_one();
    }

    int dispatch(Session &session,QFile &output)
    {
        bool trim=false;
        std::unique_lock lock(mutex);
        for (;;) {
            if (trim && !changed.wait_for(lock,std::chrono::milliseconds(250),[&]{return eof || !queue.empty();})) {
                lock.unlock();
#ifdef __GLIBC__
                malloc_trim(0);
#endif
                lock.lock();
                trim=false;
            }
            changed.wait(lock,[&]{return eof || !queue.empty();});
            if (queue.empty()) return status;
            running=queue.front();
            queue.pop_front();
            bytes-=running->size;
            changed.notify_all();
            lock.unlock();
            setCancellation(running->stop.get_token());
            Object response;
            if (!cancellation().stop_requested())
                response=running->failure.isEmpty() ? session.receive(running->data) : running->failure;
            setCancellation({});
            trim=true;
            lock.lock();
            const bool send=!running->stop.stop_requested() && !response.isEmpty();
            running.reset();
            if (!send) continue;
            lock.unlock();
            const auto message=QJsonDocument(response).toJson(QJsonDocument::Compact)+'\n';
            if (output.write(message)!=message.size() || !output.flush()) return 1;
            lock.lock();
        }
    }
};

int run(const Server &server,bool agent)
{
    Session session{server,agent,agent ? presentation::catalog(server.list()) : server.list()};
    QFile output;
    if (!output.open(stdout,QIODevice::WriteOnly)) return 1;
    Inbox inbox;
    std::jthread reader([&](std::stop_token stop){inbox.read(server.maxLine,stop);});
    return inbox.dispatch(session,output);
}
}

int serve(const Server &server) { return run(server,false); }
int serveTools(const Server &server) { return run(server,!compatibility()); }
}
