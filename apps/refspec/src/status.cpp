module;
#include <QByteArray>
#include <QCollator>
#include <QString>
#include <algorithm>
#include <stdexcept>
#include <stop_token>
#include <utility>

module refspec.git;
import :command_p;
import reliquary.git.queries;

namespace refspec {
// Sort the reviewed snapshot once on its worker. File arrows, group selections
// and Git operations must all use the same indices, including partially staged paths.
static void orderChanges(QList<Entry> &entries)
{
    if (entries.size()<2) return;
    QCollator collator(QLocale::English);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    struct Row { int group; QCollatorSortKey key; qsizetype index; };
    QList<Row> rows;
    rows.reserve(entries.size());
    for (qsizetype i=0;i<entries.size();++i) {
        const auto &entry=entries.at(i);
        rows.append({entry.conflict ? 0 : entry.staged ? 2 : 1,
                     collator.sortKey(displayPath(entry.path)),i});
    }
    std::sort(rows.begin(),rows.end(),[&](const Row &a,const Row &b) {
        if (a.group!=b.group) return a.group<b.group;
        if (const int order=a.key.compare(b.key)) return order<0;
        return entries.at(a.index).path<entries.at(b.index).path;
    });
    QList<Entry> ordered;
    ordered.reserve(entries.size());
    for (const auto &row : std::as_const(rows)) ordered.append(std::move(entries[row.index]));
    entries.swap(ordered);
}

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
    if (entries) orderChanges(*entries);
    return {result.changes,result.stashes};
}

Tallies totals(const QString &root,std::stop_token stop,WorktreeEvents *watch)
{
    return readStatus(root,stop,nullptr,watch);
}
}
