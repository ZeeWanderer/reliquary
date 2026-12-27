module;
#include <QDirListing>
#include <QFile>
#include <QSet>
#include <QString>
#include <stop_token>
#include <sys/inotify.h>
#include <unistd.h>

module refspec.git;
import :command_p;
import :cache_p;
import reliquary.git.metadata;

namespace refspec {
namespace {
constexpr int directoryLimit=2048;
int watchDirectory(int fd,const QByteArray &path)
{
    return inotify_add_watch(fd,path.constData(),IN_ONLYDIR|IN_DONT_FOLLOW|IN_CLOSE_WRITE|
                            IN_ATTRIB|IN_CREATE|IN_DELETE|IN_MOVED_TO|IN_MOVED_FROM|IN_MOVE_SELF);
}
}

// Installation, topology repair and draining share the serial workspace reader.
bool WorktreeEvents::watchParent(const QByteArray &dir)
{
    if (directories.contains(dir)) return true;
    if (directories.size()>=directoryLimit) return false;
    const int wd=watchDirectory(fd,base+'/'+dir);
    if (wd<0) return false;
    if (watched.contains(wd)) directories.remove(watched.value(wd));
    watched[wd]=dir;
    directories.insert(dir);
    return true;
}

void WorktreeEvents::trackParents(QByteArrayView path)
{
    if (fd<0) return;
    for (auto slash=path.lastIndexOf('/');slash>0;slash=path.lastIndexOf('/',slash-1)) {
        const auto dir=path.first(slash).toByteArray();
        if (directories.contains(dir)) break;
        watchParent(dir);
    }
}

WorktreeEvents::WorktreeEvents(const WatchPlans &plans,const QString &root,const QString &gitDir,
                               const QString &commonDir,std::stop_token stop)
    : base(QFile::encodeName(root)), cache(plans), root(root), gitDir(gitDir), common(commonDir)
{
    fd=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
    if (fd<0) return; // Focus and explicit refresh still work without inotify.
    local=watchDirectory(fd,QFile::encodeName(gitDir));
    shared=watchDirectory(fd,QFile::encodeName(common));
    watchRefs(stop);
    if (root.isEmpty()) return;
    rootWatch=watchDirectory(fd,base);
    reconcileDirectories(stop);
}

void WorktreeEvents::reconcileDirectories(std::stop_token stop)
{
    // A checkout can introduce a whole clean subtree absent from status.
    // Re-read the directory list only when both topology and index changed.
    if (fd<0 || base.isEmpty() || !newDirectory || !newIndex || directories.size()>=directoryLimit) return;
    newDirectory=newIndex=false;
    try {
        const auto index=reliquary::git::metadata(gitDir,"index");
        const bool cacheable=index.kind==reliquary::git::Kind::Regular && rootWatch>=0 && local>=0;
        const auto input=cache.plans->lookup(root,gitDir,common,index.stamp);
        if (cacheable && input.paths) {
            bool complete=true;
            for (const auto &dir : *input.paths) {
                if (stop.stop_requested()) return;
                if (!watchParent(dir)) { complete=false; break; }
            }
            if (complete && stamp(gitDir,"index")==index.stamp) return;
            cache.invalidate(root);
        }
        // Build this set only from the index. Status can add parents of
        // untracked files to the live subscription, never to the saved plan.
        const auto files=Runner{root,stop}.run({"ls-files","--cached","-z"}, {},false,false,16*1024*1024);
        QSet<QByteArray> tracked;
        bool complete=cacheable;
        for (qsizetype i=0;i<files.size();) {
            if (stop.stop_requested()) return;
            const auto end=files.indexOf('\0',i);
            if (end<0) return;
            const auto path=QByteArrayView(files).sliced(i,end-i);
            for (auto slash=path.lastIndexOf('/');slash>0;slash=path.lastIndexOf('/',slash-1)) {
                const auto dir=path.first(slash).toByteArray();
                if (tracked.contains(dir)) break;
                if (tracked.size()>=directoryLimit) return;
                tracked.insert(dir);
                if (!watchParent(dir)) complete=false;
            }
            i=end+1;
        }
        if (complete && stamp(gitDir,"index")==index.stamp)
            cache.plans->store(root,input,tracked.values(),stop);
    } catch (const std::exception &) {
        // Keep root and Git metadata coverage. Focus and F5 still reconcile.
        cache.invalidate(root);
    }
}

WorktreeEvents::~WorktreeEvents()
{
    if (fd>=0) close(fd);
}

void WorktreeEvents::watchRefs(std::stop_token stop)
{
    const auto path=QFile::encodeName(common);
    refs=watchDirectory(fd,path+"/refs");
    logs=watchDirectory(fd,path+"/logs");
    stashLog=watchDirectory(fd,path+"/logs/refs");
    trees=watchDirectory(fd,path+"/worktrees");
    // Loose refs may be nested arbitrarily. Never descend into objects or
    // walk the working directory. A newly moved directory may already be full.
    using Flag=QDirListing::IteratorFlag;
    for (const auto &dir : QDirListing(common+"/refs",Flag::Recursive|Flag::DirsOnly)) {
        if (stop.stop_requested() || refDirs.size()>=directoryLimit) break;
        const int wd=watchDirectory(fd,QFile::encodeName(dir.filePath()));
        if (wd>=0) refDirs.insert(wd);
    }
}

unsigned WorktreeEvents::drain(std::stop_token stop)
{
    unsigned dirty=0;
    bool topology=false, invalidate=false;
    alignas(inotify_event) char buffer[16384];
    // Limit a single delivery even under a continuous build or checkout.
    for (int batch=0;batch<16 && !stop.stop_requested();++batch) {
        const auto size=read(fd,buffer,sizeof(buffer));
        if (size<=0) break;
        for (ssize_t offset=0;offset<size;) {
            const auto *event=reinterpret_cast<const inotify_event *>(buffer+offset);
            offset+=sizeof(inotify_event)+event->len;
            const auto wd=event->wd;
            const QByteArrayView name(event->len ? event->name : "");
            const bool dir=event->mask&IN_ISDIR;
            if (event->mask&IN_Q_OVERFLOW) {
                dirty=All;
                invalidate=true;
                newDirectory=newIndex=true;
                topology=true;
            } else if (event->mask&IN_IGNORED) {
                if (wd==local || wd==rootWatch || watched.contains(wd)) invalidate=true;
                refDirs.remove(wd);
                directories.remove(watched.take(wd));
            } else if (wd==local || wd==shared) {
                // For a normal checkout both descriptors are the same.
                if (wd==local && name=="index") { dirty|=Files; newIndex=true; invalidate=true; }
                if (wd==local && (name=="HEAD" || name=="config.worktree" || name=="MERGE_HEAD" ||
                    name=="CHERRY_PICK_HEAD" || name=="REVERT_HEAD" || name=="rebase-merge" ||
                    name=="rebase-apply" || name=="sequencer")) dirty|=Refs;
                if (wd==shared && (name=="packed-refs" || name=="config" || name=="shallow")) dirty|=Refs;
                if (wd==shared && dir && (name=="refs" || name=="logs" || name=="worktrees")) {
                    topology=true;
                    dirty|=name=="logs" ? Stash : Refs;
                }
            } else if (wd==logs) {
                if (dir && name=="refs") { topology=true; dirty|=Stash; }
            } else if (wd==stashLog || (wd==refs && name=="stash")) {
                if (name=="stash") dirty|=Stash;
            } else if (wd==refs || refDirs.contains(wd) || wd==trees) {
                if (!name.endsWith(".lock")) dirty|=Refs;
                if (dir && wd!=trees) topology=true;
            } else if (name!=".git") {
                dirty|=Files;
                if (wd==rootWatch && name==".gitmodules") dirty|=Modules;
                if (dir && (event->mask&(IN_CREATE|IN_MOVED_TO))) newDirectory=true;
                if (event->mask&IN_MOVE_SELF) invalidate=true;
                if ((event->mask&IN_MOVE_SELF) && watched.contains(wd)) {
                    directories.remove(watched.take(wd));
                    inotify_rm_watch(fd,wd);
                }
            }
        }
    }
    if (invalidate) cache.invalidate(root);
    if (topology) watchRefs(stop);
    return dirty;
}
}
