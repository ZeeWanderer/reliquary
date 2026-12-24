module;
#include <QByteArray>
#include <QFile>
#include <QSet>
#include <QStringList>
#include <stdexcept>
#include <stop_token>
#include <sys/inotify.h>
#include <unistd.h>

module refspec.git;
import :command_p;

namespace refspec {
Tallies readStatus(const QString &root,std::stop_token stop,QList<Entry> *entries,WorktreeEvents *watch)
{
    // With renames disabled, porcelain v2 has one NUL record per path. The
    // stash header lets the toolbar read both counters without listing stashes.
    const auto data = Runner{root,stop}.run({"status","--porcelain=v2","-z","--show-stash",
        "--untracked-files=all","--no-renames","--ignore-submodules=none","--no-ahead-behind"},
        {},false,false,16*1024*1024);
    Tallies totals{0,0};
    auto invalid=[] { throw std::runtime_error("Invalid Git status entry."); };
    for (qsizetype start=0;start<data.size();) {
        if (stop.stop_requested()) throw std::runtime_error("Read cancelled.");
        const auto end=data.indexOf('\0',start);
        if (end<=start) invalid();
        const auto line=QByteArrayView(data).sliced(start,end-start);
        start=end+1;
        if (line.startsWith("# ")) {
            if (line.startsWith("# stash ")) {
                bool ok=false;
                totals.stashes=line.sliced(8).toInt(&ok);
                if (!ok || totals.stashes<0) invalid();
            }
            continue;
        }
        const bool untracked=line.startsWith("? ");
        const bool conflict=line.startsWith("u ");
        if (!untracked && !conflict && !line.startsWith("1 ")) invalid();
        ++totals.changes;
        // A directory containing only new files is absent from the initial index.
        const bool newPath=untracked || line.startsWith("1 A");
        if (!entries && (!watch || !newPath)) continue;
        // Only the requested Local Changes page needs byte paths, file stamps
        // and separate rows for the two sides of a partially staged file.
        qsizetype offset=0;
        const int fields=untracked ? 1 : conflict ? 10 : 8;
        for (int field=0;field<fields;++field) {
            offset=line.indexOf(' ',offset)+1;
            if (!offset || offset>=line.size()) invalid();
        }
        if (watch && newPath) watch->trackParents(line.sliced(offset));
        if (!entries) continue;
        const auto name=line.sliced(offset).toByteArray();
        const auto signature=stamp(root,name);
        const bool staged=!untracked && !conflict && line[2]!='.';
        const bool working=untracked || conflict || line[3]!='.';
        if (working) *entries << Entry{name,signature,conflict ? "!" : untracked ? "?" : QString::fromLatin1(line.sliced(3,1)),
                                      false,conflict,staged};
        if (staged) *entries << Entry{name,signature,QString::fromLatin1(line.sliced(2,1)),true,false,working};
        if (entries->size()>30000) throw std::runtime_error("More than 30,000 changes. Narrow the working set before reviewing.");
    }
    return totals;
}

namespace {
constexpr int directoryLimit=2048;
int watchDirectory(int fd,const QByteArray &path)
{
    return inotify_add_watch(fd,path.constData(),IN_ONLYDIR|IN_DONT_FOLLOW|IN_CLOSE_WRITE|
                            IN_ATTRIB|IN_CREATE|IN_DELETE|IN_MOVED_TO|IN_MOVED_FROM|IN_MOVE_SELF);
}
}

// Only the workspace's serial worker installs watches. The UI drains events.
void WorktreeEvents::trackParents(QByteArrayView path)
{
    if (fd<0) return;
    for (auto slash=path.lastIndexOf('/');slash>0 && directories.size()<directoryLimit;slash=path.lastIndexOf('/',slash-1)) {
        const auto dir=path.first(slash).toByteArray();
        if (directories.contains(dir)) break;
        directories.insert(dir);
        watchDirectory(fd,base+'/'+dir);
    }
}

WorktreeEvents::WorktreeEvents(const QString &root,const QString &gitDir,const QString &commonDir,std::stop_token stop)
    : base(QFile::encodeName(root))
{
    fd=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
    if (fd<0) return; // Focus and explicit refresh still work without inotify.
    index=watchDirectory(fd,QFile::encodeName(gitDir));
    refs=watchDirectory(fd,QFile::encodeName(commonDir+"/refs"));
    logs=watchDirectory(fd,QFile::encodeName(commonDir+"/logs/refs"));
    watchDirectory(fd,base);
    // Read the index once per activation without walking ignored build trees.
    try {
        const auto files=Runner{root,stop}.run({"ls-files","--cached","-z"}, {},false,false,16*1024*1024);
        for (qsizetype i=0;i<files.size() && directories.size()<directoryLimit && !stop.stop_requested();) {
            const auto end=files.indexOf('\0',i);
            if (end<0) break;
            trackParents(QByteArrayView(files).sliced(i,end-i));
            i=end+1;
        }
    } catch (const std::exception &) {
        // Watch the root and Git metadata even if the directory list exceeds the budget.
    }
}

WorktreeEvents::~WorktreeEvents()
{
    if (fd>=0) close(fd);
}

bool WorktreeEvents::changed() const
{
    bool dirty=false;
    alignas(inotify_event) char buffer[16384];
    for (;;) {
        const auto size=read(fd,buffer,sizeof(buffer));
        if (size<=0) return dirty;
        for (ssize_t offset=0;offset<size;) {
            const auto *event=reinterpret_cast<const inotify_event *>(buffer+offset);
            offset+=sizeof(inotify_event)+event->len;
            const QByteArrayView name(event->len ? event->name : "");
            if (event->mask&IN_Q_OVERFLOW) dirty=true;
            else if (event->wd==index) dirty |= name=="index" || name=="HEAD" || name=="packed-refs";
            else if (event->wd==refs || event->wd==logs) dirty |= name=="stash";
            else dirty |= name!=".git";
        }
    }
}
}
