module;
#include <QCoreApplication>
#include <QObject>
#include <exception>
#include <QString>
#include <functional>
#include <stop_token>
#include <vector>
#include <utility>

export module reliquary.jobs;

export namespace reliquary::jobs {
enum class Lane { Io, Cpu, Write, Settings };
enum class Priority { Control, Foreground, Visible, Prefetch, Idle };
using Delivery = std::function<void()>;
using Work = std::function<Delivery(std::stop_token)>;

struct Options {
    QString resource; // exclusive across owners. Writes also preserve admission order
    qsizetype bytes = 0;
    // Unexpected worker failure, delivered with the same lifetime and generation
    // checks as success. A write may already have taken effect. Never replay it.
    Delivery onFailure = {};
};

// Operation keys and step names are trace labels. Use stable, nonpersonal
// names. Put private paths and identities in captures or Options::resource.
// Call on GUI thread. Replaces previous work for (owner,key) except for
// commands, which survive detachment. Writes are ordered per nonempty
// resource. Settings are serial even without a resource.
// Return false on overload. Catch domain errors in work and return a UI closure.
// The closure is delivered only to a still-live owner and current generation.
bool submit(QObject *owner, QString key, Lane lane, Priority priority, Work work,
            Options options = {});
// Keep the two halves separate. The core receives a stop token and returns
// a value. Only the receiver callback may access presentation state.
template<class Compute, class Present>
bool request(QObject *owner, QString key, Lane lane, Priority priority,
             Compute compute, Present present, Options options = {})
{
    return submit(owner,std::move(key),lane,priority,
        [compute=std::move(compute),present=std::move(present)](std::stop_token token) mutable {
            auto result=compute(token);
            return [present=std::move(present),result=std::move(result)]() mutable {
                present(std::move(result));
            };
        },std::move(options));
}

// A read plan is in topological order. The final step must depend on
// all other steps. Only its delivery runs on the UI thread.
struct Step {
    QString name;
    Lane lane;
    std::vector<unsigned> inputs;
    Work run;
};
bool submitGraph(QObject *owner, QString key, Priority priority,
                 std::vector<Step> steps, Options options = {});
// Send a launch batch before constructing the scene. Otherwise reads are
// coalesced until the next event turn. This never waits for a worker.
void dispatch();
// Run ownership arbitration and path discovery without a nested event loop.
// The caller retains the session and its lease until exec returns and drains.
template<class Prepare, class Open>
int launch(Prepare prepare, Open open)
{
    QObject owner;
    auto present=[open=std::move(open)](auto result) mutable {
        try {
            open(std::move(result));
        } catch (const std::exception &e) {
            qCritical("%s",e.what());
            QCoreApplication::exit(1);
        }
    };
    if (!request(&owner,"desktop.start",Lane::Io,Priority::Control,
                 std::move(prepare),std::move(present),{.onFailure=[] {
                     qCritical("Desktop startup failed");
                     QCoreApplication::exit(1);
                 }})) return 1;
    dispatch();
    return QCoreApplication::exec();
}

void cancel(QObject *owner, const QString &key);
void prioritize(QObject *owner, const QString &key, Priority priority);
// An external producer bounds the number of outstanding tasks and owns
// the completion protocol (e.g. QQuickAsyncImageProvider).
void compute(QString label, std::function<void()> task);
void beforeDrain(Delivery flush); // enqueue pending writes after view destruction
void frameSwapped(); // optional presentation marker from the GUI
void drain(); // process teardown only, after exec()
struct DrainOnExit { ~DrainOnExit() { drain(); } };
// Includes deliveries still queued to their owners on the application thread.
bool pendingWrites(bool includeSettings=true);
// Report completion of commands accepted so far, optionally for one resource.
void fence(QObject *owner, Delivery done, QString resource = {});
}
