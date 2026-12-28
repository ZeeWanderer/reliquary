module;
#include <QObject>
#include <QThread>
#include <QThreadPool>
#include <memory>
#include <stop_token>
#include <utility>

export module refspec.requests;
export import reliquary.jobs;

export namespace refspec {
namespace jobs = reliquary::jobs;

// The app owns demand and cancellation (visibility, user requests, passive
// checks). The runtime owns worker scheduling and GUI receiver lifetime.
template<class Read, class Publish>
bool request(QObject *owner, QString key, jobs::Priority priority, Read read, Publish publish,
             jobs::Options options = {}, std::stop_source source = std::stop_source{std::nostopstate})
{
    return jobs::submit(owner,std::move(key),jobs::Lane::Io,priority,
        [read=std::move(read),publish=std::move(publish),source](std::stop_token stopped) mutable {
            // Propagate runtime detachment and shutdown to Git subprocesses.
            // The UI may independently cancel a single generation of a read.
            std::stop_callback bridge(stopped,[source]() mutable {source.request_stop();});
            return [publish=std::move(publish),result=read()]() mutable {
                publish(std::move(result));
            };
        },std::move(options));
}

// Only thread-neutral data. Last release may otherwise recursively remove
// temporary files or wait for FSEvents callbacks on the window thread.
template<class T,class... Args>
std::shared_ptr<T> backgroundLifetime(Args&&... args)
{
    return std::shared_ptr<T>(new T(std::forward<Args>(args)...),[](T *value) {
        if (QThread::isMainThread()) QThreadPool::globalInstance()->start([value]{delete value;});
        else delete value;
    });
}
}
