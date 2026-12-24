module;
#include <QByteArray>
#include <QFile>
#include <QSet>
#include <QStringList>
#include <stdexcept>
#include <stop_token>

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
}
