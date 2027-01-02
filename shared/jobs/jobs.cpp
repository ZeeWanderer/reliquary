module;
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSemaphore>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <optional>
#include <stop_token>
#include <utility>

module reliquary.jobs;
import :compute_p;

namespace reliquary::jobs {
namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
constexpr int capacity = 256, reserved = 32, maxSteps = 64;
constexpr qsizetype byteLimit = 192 * 1024 * 1024;

enum class Phase { Waiting, Running, Done };

bool command(Lane lane)
{
    return lane == Lane::Write || lane == Lane::Settings;
}

// The GUI alone reads the owner. The dispatcher owns scheduling fields.
// The atomic bit revokes publication before cooperative stop can run.
struct Request {
    quint64 serial;
    QPointer<QObject> owner;
    QMetaObject::Connection detached;
    QString key;
    Priority priority;
    std::vector<Step> steps;
    Options options;
    std::vector<Phase> phase;
    std::stop_source stop;
    std::atomic_bool stale = false;
    // Failure stops dependent steps, but still owes the owner a terminal result.
    std::atomic_bool failed = false;
    bool stopped() const { return stale || failed; }
    Clock::time_point requested = Clock::now();
    Delivery delivery;
    bool durable() const { return command(steps.front().lane); }
    bool running() const { return std::ranges::find(phase, Phase::Running) != phase.end(); }
};
using Job = std::shared_ptr<Request>;

struct Trace {
    QString path = qEnvironmentVariable("RELIQUARY_JOB_TRACE");
    QJsonArray rows;
    Clock::time_point origin = Clock::now();

    qint64 timestamp(Clock::time_point point) const
    {
        return std::chrono::duration_cast<std::chrono::microseconds>(point-origin).count();
    }

    void sample(Clock::time_point at, qint64 gap)
    {
        if (rows.size()>=32768) return;
        rows.append(QJsonObject{{"us",timestamp(at)},{"event",gap ? "pulse" : "frame"},{"gap",gap}});
    }

    void event(const Request &job, int index, const char *what, Clock::time_point at=Clock::now())
    {
        if (path.isEmpty() || rows.size() >= 32768) return;
        auto &step = job.steps[index];
        QJsonArray deps;
        for (auto input : step.inputs) deps.append(int(input));
        rows.append(QJsonObject{{"us",timestamp(at)},{"requested",timestamp(job.requested)},
            {"job",qint64(job.serial)},{"key",job.key},{"node",index},{"name",step.name},
            {"after",deps},{"lane",int(step.lane)},{"priority",int(job.priority)},{"event",what},
            {"bytes",qint64(job.options.bytes)}});
    }

    void flush()
    {
        if (rows.isEmpty()) return;
        QFile out(path);
        if (out.open(QIODevice::WriteOnly | QIODevice::Append)) {
            out.write(QJsonDocument(rows).toJson(QJsonDocument::Compact));
            out.write("\n");
        }
        rows = {};
    }
};

class Dispatcher final : public QObject {
public:
    std::function<void(Job)> publish;
    void sample(Clock::time_point at, qint64 gap) { trace.sample(at,gap); }

    void enqueue(Job job)
    {
        for (int i=0;i<int(job->steps.size());++i) trace.event(*job,i,"request",job->requested);
        queue.push_back(std::move(job));
        schedule();
    }

    void changed(const Job &job, Priority priority)
    {
        job->priority = priority;
        trace.event(*job,0,job->stale ? "cancel" : "rank");
        schedule();
    }

    void retire(Job job,Clock::time_point start,Clock::time_point end,bool applied)
    {
        auto terminal=int(job->steps.size()-1);
        if (applied) trace.event(*job,terminal,"deliver",start);
        trace.event(*job,terminal,applied ? "apply" : "discard",end);
        // Destroy potentially large results on this thread.
    }

    void finish(QSemaphore *done)
    {
        barrier = done;
        schedule();
    }

private:
    QThreadPool workers;
    std::deque<Job> queue;
    QSemaphore *barrier = nullptr;
    Trace trace;
    int active[4] = {};
    int speculative[4] = {};

    bool eligible(const Job &job, int i) const
    {
        const Step &step = job->steps[i];
        const auto lane = int(step.lane);
        constexpr int limits[] = {4,4,2,1};
        if (active[lane] >= limits[lane]) return false;
        if (!job->durable() && job->priority >= Priority::Prefetch && speculative[lane]>=2) return false;
        if (!std::ranges::all_of(step.inputs,[&](unsigned n){return job->phase[n]==Phase::Done;}))
            return false;

        // The resource can be a worktree, a catalogue or an owned session.
        // Never log it. Unrelated resources can progress independently.
        for (const auto &other : queue) {
            if (other==job) continue;
            const bool earlier = other->serial < job->serial;
            if (step.lane == Lane::Settings && earlier && other->steps[0].lane == Lane::Settings)
                return false;
            if (job->options.resource.isEmpty() || job->options.resource != other->options.resource) continue;
            if (other->running() || (earlier && (job->durable() || other->durable()))) return false;
        }
        return true;
    }

    Delivery prepare(const Job &job, int i)
    {
        const auto lane = job->steps[i].lane;
        const auto low = job->priority >= Priority::Prefetch;
        job->phase[i] = Phase::Running;
        ++active[int(lane)];
        if (low) ++speculative[int(lane)];
        trace.event(*job,i,"admit");
        return [this,job,i,lane,low] {
            if (!trace.path.isEmpty())
                QMetaObject::invokeMethod(this,[this,job,i,at=Clock::now()] { trace.event(*job,i,"start",at); });
            Delivery result;
            bool failed = false;
            try {
                if (!job->stopped()) result = job->steps[i].run(job->stop.get_token());
            } catch (...) {
                failed = true;
                job->failed = true;
                if (!job->options.onFailure) qWarning("Unhandled background operation error");
            }
            QMetaObject::invokeMethod(this,[this,job,i,lane,low,failed,at=Clock::now(),result=std::move(result)]() mutable {
                --active[int(lane)];
                if (low) --speculative[int(lane)];
                job->phase[i] = Phase::Done;
                trace.event(*job,i,failed ? "error" : "finish",at);
                if (i+1==int(job->steps.size())) job->delivery = std::move(result);
                schedule();
            }, Qt::QueuedConnection);
        };
    }

    void dispatch(const Job &job, int i)
    {
        if (job->steps[i].lane!=Lane::Cpu) {
            workers.start(prepare(job,i));
            return;
        }
        // Transfer a small all-CPU tail only once its external prerequisites
        // have finished. Large or mixed graphs remain reprioritizable between
        // steps. Charge each submitted node, even a join, to bound run-ahead.
        const int lane=int(Lane::Cpu);
        const int remaining=int(std::ranges::count(job->phase,Phase::Waiting));
        if (remaining>1 && remaining<=4-active[lane] && !job->running() &&
            (job->priority<Priority::Prefetch || remaining<=2-speculative[lane])) {
            std::vector<Kernel> kernels;
            std::vector<unsigned> ids(job->steps.size());
            for (unsigned n=0;n<job->steps.size();++n) {
                if (job->phase[n]==Phase::Done) continue;
                const auto &step=job->steps[n];
                if (step.lane!=Lane::Cpu) break;
                ids[n]=unsigned(kernels.size());
                auto &kernel=kernels.emplace_back();
                kernel.name=step.name.toStdString();
                for (auto dep:step.inputs)
                    if (job->phase[dep]!=Phase::Done) kernel.after.push_back(ids[dep]);
            }
            if (int(kernels.size())==remaining) {
                for (unsigned n=0;n<job->steps.size();++n)
                    if (job->phase[n]==Phase::Waiting) kernels[ids[n]].run=prepare(job,n);
                computePlan(std::move(kernels));
                return;
            }
        }
        compute(job->steps[i].name,prepare(job,i));
    }

    void schedule()
    {
        for (auto it=queue.begin();it!=queue.end();) {
            const auto &job=*it;
            if (job->stopped() && !job->stop.stop_requested()) job->stop.request_stop();
            if ((!job->stopped() && job->phase.back()!=Phase::Done) || job->running()) {
                ++it;
                continue;
            }
            publish(job);
            it=queue.erase(it);
        }
        while (true) {
            Job choice;
            int index=0, best=99;
            const auto now=Clock::now();
            for (const auto &job:queue) {
                if (job->stopped()) continue;
                int rank=int(job->priority);
                if (rank>1 && rank<=int(Priority::Visible) && now-job->requested > 250ms) --rank;
                if (rank>=best) continue;
                for (int i=0;i<int(job->steps.size());++i) {
                    if (job->phase[i]!=Phase::Waiting || !eligible(job,i)) continue;
                    choice=job;
                    index=i;
                    best=rank;
                    break;
                }
            }
            if (!choice) break;
            dispatch(choice,index);
        }
        if (barrier && queue.empty()) {
            trace.flush();
            std::exchange(barrier,nullptr)->release();
        }
    }
public:
    Dispatcher() { workers.setMaxThreadCount(7); }
};

class Runtime final : public QObject {
    QThread coordinator;
    Dispatcher *dispatcher = new Dispatcher;
    std::vector<Job> accepted;
    std::vector<Job> pending;
    std::vector<Delivery> flushers;
    std::deque<Job> replies;
    struct Fence { quint64 serial; QPointer<QObject> owner; Delivery done; QString resource; };
    std::vector<Fence> fences;
    quint64 serial = 0;
    qsizetype bytes = 0;
    bool scheduled = false;
    bool finishing = false;
    bool tracing = qEnvironmentVariableIsSet("RELIQUARY_JOB_TRACE");

    void submitPending()
    {
        for (const auto &job : pending)
            QMetaObject::invokeMethod(dispatcher,[d=dispatcher,job] { d->enqueue(job); });
        pending.clear();
    }

    void checkFences()
    {
        for (auto it=fences.begin();it!=fences.end();) {
            if (std::ranges::any_of(accepted,[&](const auto &job) {
                return job->durable() && job->serial<=it->serial &&
                       (it->resource.isEmpty() || job->options.resource==it->resource);
            })) { ++it; continue; }
            if (it->owner) QTimer::singleShot(0,it->owner,std::move(it->done));
            it=fences.erase(it);
        }
    }

    void deliver()
    {
        const auto deadline=Clock::now()+1500us;
        do {
            auto job=std::move(replies.front());
            replies.pop_front();
            std::erase(accepted,job);
            QObject::disconnect(job->detached);
            bytes-=job->options.bytes;
            const auto start=Clock::now();
            auto &outcome=job->failed ? job->options.onFailure : job->delivery;
            const bool applied=!job->stale && job->owner && outcome;
            if (applied) outcome();
            QMetaObject::invokeMethod(dispatcher,[d=dispatcher,job=std::move(job),start,end=Clock::now(),applied]() mutable {
                d->retire(std::move(job),start,end,applied);
            });
            checkFences();
        } while (!replies.empty() && Clock::now()<deadline);
        scheduled=!replies.empty();
        if (scheduled) QTimer::singleShot(1,this,&Runtime::deliver);
    }

public:
    explicit Runtime(QObject *parent):QObject(parent)
    {
        dispatcher->publish=[this](Job job) {
            QMetaObject::invokeMethod(this,[this,job=std::move(job)]() mutable {
                replies.push_back(std::move(job));
                if (!std::exchange(scheduled,true)) QTimer::singleShot(0,this,&Runtime::deliver);
            });
        };
        coordinator.setObjectName("reliquary.jobs");
        dispatcher->moveToThread(&coordinator);
        connect(&coordinator,&QThread::finished,dispatcher,&QObject::deleteLater);
        coordinator.start();
        if (tracing) {
            auto *pulse=new QTimer(this);
            pulse->setTimerType(Qt::PreciseTimer);
            connect(pulse,&QTimer::timeout,this,[this,previous=Clock::time_point{}]() mutable {
                auto now=Clock::now();
                if (previous!=Clock::time_point{})
                    sample(std::chrono::duration_cast<std::chrono::microseconds>(now-previous).count());
                previous=now;
            });
            pulse->start(8);
        }
    }

    void sample(qint64 gap)
    {
        if (tracing)
            QMetaObject::invokeMethod(dispatcher,[d=dispatcher,at=Clock::now(),gap] { d->sample(at,gap); });
    }

    ~Runtime() override {
        coordinator.quit();
        coordinator.wait();
    }

    void finish()
    {
        finishing=true;
        for (auto &flush:std::exchange(flushers,{})) flush();
        for (const auto &job:accepted)
            if (!job->durable()) job->stale=true;
        submitPending();
        QSemaphore done;
        QMetaObject::invokeMethod(dispatcher,[d=dispatcher,&done] { d->finish(&done); });
        done.acquire();
    }

    void onDrain(Delivery flush) { flushers.push_back(std::move(flush)); }
    void dispatch() { submitPending(); }

    void change(QObject *owner, const QString &key, std::optional<Priority> priority)
    {
        for (const auto &job:accepted) {
            if (job->owner!=owner || job->key!=key || job->durable() || job->stale) continue;
            if (!priority) job->stale=true;
            if (std::ranges::find(pending,job)!=pending.end()) {
                if (priority) job->priority=*priority;
                continue;
            }
            QMetaObject::invokeMethod(dispatcher,[d=dispatcher,job,priority] {
                d->changed(job,priority.value_or(job->priority));
            });
        }
    }

    bool writes(bool includeSettings) const {
        return std::ranges::any_of(accepted,[=](const auto &job) {
            return includeSettings ? job->durable() : job->steps.front().lane==Lane::Write;
        });
    }

    void fenceFor(QObject *owner,Delivery done,QString resource) {
        fences.push_back({serial,owner,std::move(done),std::move(resource)});
        checkFences();
    }

    bool accept(QObject *owner,QString key,Priority priority,std::vector<Step> steps,Options options)
    {
        const bool durable=command(steps.front().lane);
        if (!owner || owner->thread()!=thread() || key.isEmpty() || options.bytes<0) return false;
        // A burst of changes in one event turn consumes one slot. Before a
        // command, transfer earlier reads so resource ordering is preserved.
        // No more GUI turns will free admission slots at process teardown.
        // Allow one final, coalesced preferences patch even at saturation.
        const int limit=durable ? capacity + int(finishing && steps.front().lane==Lane::Settings)
                                : capacity-reserved;
        const bool first=pending.empty();
        const auto previous=std::ranges::find_if(pending,[&](const auto &job) {
            return !durable && job->owner==owner && job->key==key;
        });
        if (previous!=pending.end()) {
            if (options.bytes>byteLimit-bytes+(*previous)->options.bytes) return false;
            bytes-=(*previous)->options.bytes;
            QObject::disconnect((*previous)->detached);
            std::erase(accepted,*previous);
            pending.erase(previous);
        } else if (accepted.size()>=size_t(limit) ||
                   options.bytes>byteLimit-bytes) return false;
        if (!durable) change(owner,key,std::nullopt);
        auto job=std::make_shared<Request>();
        job->serial=++serial;
        job->owner=owner;
        job->key=std::move(key);
        job->priority=priority;
        job->steps=std::move(steps);
        job->options=std::move(options);
        job->phase.resize(job->steps.size(),Phase::Waiting);
        if (!durable) {
            job->detached=connect(owner,&QObject::destroyed,this,[this,weak=std::weak_ptr<Request>(job)] {
                auto item=weak.lock();
                if (item && !item->stale.exchange(true))
                    QMetaObject::invokeMethod(dispatcher,[d=dispatcher,item] {d->changed(item,item->priority);});
            });
        }
        bytes+=job->options.bytes;
        accepted.push_back(job);
        pending.push_back(job);
        if (durable) submitPending();
        else if (first) QTimer::singleShot(0,this,&Runtime::submitPending);
        return true;
    }
};

QPointer<Runtime> service;
Runtime &runtime()
{
    Q_ASSERT(qApp && QThread::currentThread()==qApp->thread());
    if (!service) {
        service=new Runtime(qApp);
        // Also cover QtTest harnesses without a desktop main. Once Qt starts
        // deleting app children it can no longer dispatch a queued barrier.
        qAddPostRoutine(drain);
    }
    return *service;
}
}

bool submit(QObject *owner,QString key,Lane lane,Priority priority,Work work,Options options)
{
    if (!work) return false;
    std::vector<Step> plan;
    plan.push_back({key,lane,{},std::move(work)});
    return runtime().accept(owner,std::move(key),priority,std::move(plan),std::move(options));
}

bool submitGraph(QObject *owner,QString key,Priority priority,std::vector<Step> steps,Options options)
{
    if (steps.empty() || steps.size()>maxSteps) return false;
    std::vector<bool> required(steps.size());
    required.back()=true;
    for (int i=int(steps.size())-1;i>=0;--i) {
        const auto &step=steps[i];
        if (!required[i] || command(step.lane) || !step.run || step.name.isEmpty()) return false;
        for (unsigned dep:step.inputs) {
            if (dep>=unsigned(i)) return false;
            required[dep]=true;
        }
    }
    return runtime().accept(owner,std::move(key),priority,std::move(steps),std::move(options));
}

void cancel(QObject *owner,const QString &key) { if (service) service->change(owner,key,std::nullopt); }
void dispatch() { if (service) service->dispatch(); }
void prioritize(QObject *owner,const QString &key,Priority rank) { if (service) service->change(owner,key,rank); }
bool pendingWrites(bool includeSettings) { return service && service->writes(includeSettings); }
void fence(QObject *owner,Delivery done,QString resource)
{
    runtime().fenceFor(owner,std::move(done),std::move(resource));
}
void beforeDrain(Delivery flush) { runtime().onDrain(std::move(flush)); }
void frameSwapped() { if (service) service->sample(0); }
void drain()
{
    if (!service) return;
    service->finish();
    delete service.data();
}
}
