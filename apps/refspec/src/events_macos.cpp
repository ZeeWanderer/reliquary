module;
#include <CoreServices/CoreServices.h>
#include <dispatch/dispatch.h>
#include <fcntl.h>
#include <unistd.h>
#include <atomic>
#include <cerrno>
#include <memory>
#include <stop_token>
#include <QFile>
#include <QFileInfo>
#include <QString>

module refspec.git;

namespace refspec {
namespace {
QByteArray canonical(const QString &path)
{
    if (path.isEmpty()) return {};
    return QFile::encodeName(QFileInfo(path).canonicalFilePath());
}

bool inside(QByteArrayView path, QByteArrayView root)
{
    return !root.empty() && path.startsWith(root) &&
           (path.size()==root.size() || path[root.size()]=='/');
}
}

// FSEvents delivers recursive batches on a private queue. Wake Qt once per
// pending batch, regardless of how many files a checkout replaces.
struct WorktreeEvents::Stream {
    QByteArray tree, git, common;
    int pipeEnds[2]={-1,-1};
    dispatch_queue_t queue=nullptr;
    FSEventStreamRef source=nullptr;
    std::atomic<unsigned> pending{0};
    bool started=false;

    unsigned classify(QByteArrayView path) const
    {
        if (path==tree || path==git || path==common) return All;
        if (inside(path,git)) {
            const auto name=path.sliced(git.size()+1);
            if (name=="index") return Files;
            if (name=="HEAD" || name=="config.worktree" || name=="MERGE_HEAD" ||
                name=="CHERRY_PICK_HEAD" || name=="REVERT_HEAD" || inside(name,"rebase-merge") ||
                inside(name,"rebase-apply") || inside(name,"sequencer")) return Refs;
        }
        if (inside(path,common)) {
            const auto name=path.sliced(common.size()+1);
            if (name=="refs/stash" || name=="logs/refs/stash") return Stash;
            if (name.endsWith(".lock")) return 0;
            if (name=="packed-refs" || name=="config" || name=="shallow" || inside(name,"refs") ||
                name=="worktrees" || (name.startsWith("worktrees/") && !name.sliced(10).contains('/')))
                return Refs;
            return 0; // Ignore object packs, reflogs and other worktrees' indexes.
        }
        if (inside(path,git) || !inside(path,tree)) return 0;
        if (path.sliced(tree.size()+1)==".gitmodules") return Files|Modules;
        return inside(path.sliced(tree.size()+1),".git") ? 0 : Files;
    }

    static void receive(ConstFSEventStreamRef, void *context, size_t count, void *paths,
                        const FSEventStreamEventFlags flags[], const FSEventStreamEventId[])
    {
        auto &self=*static_cast<Stream *>(context);
        unsigned changes=0;
        for (size_t i=0; i<count && changes!=All; ++i) {
            if (flags[i] & (kFSEventStreamEventFlagMustScanSubDirs | kFSEventStreamEventFlagRootChanged |
                            kFSEventStreamEventFlagUserDropped | kFSEventStreamEventFlagKernelDropped))
                changes=All;
            else {
                // APFS preserves the spelling used to create the directory.
                // Compare both sides in Qt's decomposed filesystem form.
                const auto path=static_cast<char **>(paths)[i];
                changes|=self.classify(QFile::encodeName(QString::fromUtf8(path)));
            }
        }
        if (changes && !self.pending.fetch_or(changes)) {
            while (write(self.pipeEnds[1],"x",1)<0 && errno==EINTR) {}
        }
    }

    bool start()
    {
        if (git.isEmpty() || common.isEmpty() || pipe(pipeEnds)) return false;
        for (int end : pipeEnds)
            if (fcntl(end,F_SETFD,FD_CLOEXEC)<0 || fcntl(end,F_SETFL,O_NONBLOCK)<0) return false;
        queue=dispatch_queue_create("org.reliquary.refspec.events",DISPATCH_QUEUE_SERIAL);
        if (!queue) return false;
        auto roots=CFArrayCreateMutable(nullptr,0,&kCFTypeArrayCallBacks);
        for (const auto &root : {tree,git,common}) {
            if (root.isEmpty()) continue;
            auto path=CFStringCreateWithFileSystemRepresentation(nullptr,root.constData());
            if (!path) { CFRelease(roots); return false; }
            if (!CFArrayContainsValue(roots,CFRangeMake(0,CFArrayGetCount(roots)),path))
                CFArrayAppendValue(roots,path);
            CFRelease(path);
        }
        FSEventStreamContext context{0,this,nullptr,nullptr,nullptr};
        source=FSEventStreamCreate(nullptr,receive,&context,roots,kFSEventStreamEventIdSinceNow,0.06,
                                  kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagWatchRoot |
                                  kFSEventStreamCreateFlagNoDefer);
        CFRelease(roots);
        if (!source) return false;
        FSEventStreamSetDispatchQueue(source,queue);
        started=FSEventStreamStart(source);
        return started;
    }

    ~Stream()
    {
        if (started) FSEventStreamStop(source);
        if (source) {
            FSEventStreamInvalidate(source);
            dispatch_sync_f(queue,nullptr,[](void *) {}); // Finish callbacks before closing their pipe.
            FSEventStreamRelease(source);
        }
        if (queue) dispatch_release(queue);
        for (int end : pipeEnds)
            if (end>=0) close(end);
    }
};

WorktreeEvents::WorktreeEvents(const WatchPlans &,const QString &root,const QString &gitDir,const QString &commonDir,std::stop_token stop)
{
    if (stop.stop_requested()) return;
    stream=std::make_unique<Stream>();
    stream->tree=canonical(root);
    stream->git=canonical(gitDir);
    stream->common=canonical(commonDir);
    if (stream->start()) fd=stream->pipeEnds[0];
    else stream.reset(); // Manual refresh and focus checks remain available.
}

WorktreeEvents::~WorktreeEvents()=default;

unsigned WorktreeEvents::drain(std::stop_token)
{
    if (!stream) return 0;
    char byte;
    while (read(fd,&byte,1)<0 && errno==EINTR) {}
    return stream->pending.exchange(0);
}

// The kernel already covers new directories, including moved subtrees.
void WorktreeEvents::trackParents(QByteArrayView) {}
void WorktreeEvents::reconcileDirectories(std::stop_token) {}
}
