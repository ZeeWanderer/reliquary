module;
#include <QByteArray>
#include <QString>
#include <stdexcept>
#include <stop_token>

module refspec.git;
import :command_p;
import reliquary.git.queries;

namespace refspec {
Tallies readStatus(const QString &root,std::stop_token stop,QList<Entry> *entries,WorktreeEvents *watch)
{
    using namespace reliquary::git;
    if (watch) watch->reconcileDirectories(stop);
    const auto paths=entries ? Paths::All : watch ? Paths::New : Paths::None;
    const auto result=status({root,gitProgram(),stop},{.paths=paths,.stashes=true,.inspectSubmodules=true},
                              [&](StatusEntry entry) {
        if (watch && (entry.untracked || entry.index=='A')) watch->trackParents(entry.path);
        if (!entries) return;
        const auto name=entry.path.toByteArray();
        const auto signature=stamp(root,name);
        const bool staged=!entry.untracked && !entry.conflict && entry.index!='.';
        const bool working=entry.untracked || entry.conflict || entry.worktree!='.';
        if (working) *entries << Entry{name,signature,entry.conflict ? "!" : QString(QChar::fromLatin1(entry.worktree)),
                                      false,entry.conflict,staged};
        if (staged) *entries << Entry{name,signature,QString(QChar::fromLatin1(entry.index)),true,false,working};
        if (entries->size()>30000)
            throw std::runtime_error("More than 30,000 changes. Narrow the working set before reviewing.");
    });
    return {result.changes,result.stashes};
}

Tallies totals(const QString &root,std::stop_token stop,WorktreeEvents *watch)
{
    return readStatus(root,stop,nullptr,watch);
}
}
