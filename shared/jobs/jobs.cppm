module;
#include <QObject>
#include <QString>
#include <functional>
#include <stop_token>
#include <vector>

export module reliquary.jobs;

export namespace reliquary::jobs {
enum class Lane { Io, Cpu, Write, Settings };
enum class Priority { Control, Foreground, Visible, Prefetch, Idle };
using Delivery = std::function<void()>;
using Work = std::function<Delivery(std::stop_token)>;

struct Options {
    QString resource; // exclusive across owners. Writes also preserve admission order
    qsizetype bytes = 0;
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
void cancel(QObject *owner, const QString &key);
void prioritize(QObject *owner, const QString &key, Priority priority);
// An external producer bounds the number of outstanding tasks and owns
// the completion protocol (e.g. QQuickAsyncImageProvider).
void compute(QString label, std::function<void()> task);
void beforeDrain(Delivery flush); // enqueue pending writes after view destruction
void frameSwapped(); // optional presentation marker from the GUI
void drain(); // process teardown only, after exec()
struct DrainOnExit { ~DrainOnExit() { drain(); } };
// Report completion of commands accepted so far, optionally for one resource.
void fence(QObject *owner, Delivery done, QString resource = {});
}
