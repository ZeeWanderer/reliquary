#include "gitpanel.h"
#include <stop_token>
import reliquary.jobs;
import tracker.git;

using namespace tracker::git;

void GitPanel::attach(const QString &directory, bool fresh)
{
    ++generation;
    root = directory;
    data.clear();
    snapshot.clear();
    running.clear();
    feedback.clear();
    error = false;
    emit changed();
    if (fresh) initialize();
}

struct GitPanel::Task {
    Action action;
    QString label, argument, path;
};

void GitPanel::inspect()
{
    start({Action::Inspect, "Checking local changes…"});
}
void GitPanel::initialize()
{
    start({Action::Initialize, "Initializing Git…"});
}
void GitPanel::commit(const QString &title)
{
    start({Action::Commit, "Committing changes…", title});
}
void GitPanel::addOrigin(const QString &url)
{
    start({Action::AddOrigin, "Adding origin…", url.trimmed()});
}
void GitPanel::push()
{
    start({Action::Push, "Pushing commits…"});
}
void GitPanel::clone(const QString &url, const QString &path)
{
    start({Action::Clone, "Cloning and checking cards…", url.trimmed(), path});
}
void GitPanel::create(const QString &path)
{
    start({Action::Create, "Creating catalogue…", {}, path});
}
void GitPanel::open(const QString &path)
{
    start({Action::Open, "Checking catalogue…", {}, path});
}

void GitPanel::start(const Task &task)
{
    if (!running.isEmpty() || root.isEmpty()) return;
    running = task.label;
    feedback.clear();
    error = false;
    emit changed();
    using namespace reliquary::jobs;
    const auto lane = task.action==Action::Inspect || task.action==Action::Open ? Lane::Io : Lane::Write;
    const Request request{task.action,root,task.argument,task.path,snapshot};
    if (!submit(this,"tracker.git",lane,Priority::Foreground,
            [this,request,epoch=generation](std::stop_token) {
                return [this,epoch,action=request.action,report=run(request)] {
                    if (epoch!=generation) return;
                    running.clear();
                    data = report.details;
                    snapshot = report.snapshot;
                    feedback = report.message;
                    error = report.failed;
                    emit changed();
                    if (!report.opened.isEmpty()) emit openRequested(report.opened);
                    if (report.failed && action == Action::Initialize) emit warning(report.message);
                    if (!report.failed) emit completed();
                };
            },{.resource=root,.onFailure=[this,epoch=generation] {
                if (epoch!=generation) return;
                running.clear();
                error=true;
                feedback="Git operation interrupted. Check the repository.";
                emit changed();
            }})) {
        running.clear();
        error = true;
        feedback = "Git queue busy. Try again.";
        emit changed();
    }
}
