#include "gitpanel.h"
#include <QFileInfo>
#include <QFutureWatcher>
#include <QStandardPaths>
#include <QtConcurrentRun>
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
    if (fresh && !QFileInfo::exists(directory + "/.git") && !QStandardPaths::findExecutable("git").isEmpty())
        initialize();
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
    auto *job = new QFutureWatcher<Report>(this);
    connect(job, &QFutureWatcher<Report>::finished, this, [this, job, epoch = generation, action = task.action] {
        job->deleteLater();
        if (epoch != generation) return;
        const auto report = job->result();
        running.clear();
        data = report.details;
        snapshot = report.snapshot;
        feedback = report.message;
        error = report.failed;
        emit changed();
        if (!report.opened.isEmpty()) emit openRequested(report.opened);
        if (report.failed && action == Action::Initialize) emit warning(report.message);
        if (!report.failed) emit completed();
    });
    job->setFuture(QtConcurrent::run(run, Request{task.action, root, task.argument, task.path, snapshot}));
}
