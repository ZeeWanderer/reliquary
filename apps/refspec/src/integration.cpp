module;
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QVariant>
#include <algorithm>
#include <stdexcept>

module refspec.git;
import :command_p;

namespace refspec {
namespace {
void check(bool ok,const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

void commitId(const QString &id)
{
    static const QRegularExpression object("^(?:[0-9a-f]{40}|[0-9a-f]{64})$");
    check(object.match(id).hasMatch(),"Choose a commit revision.");
}

QStringList sequence(const QVariantMap &target)
{
    const auto list=target["ids"].toStringList();
    return list.isEmpty() ? QStringList{target["id"].toString()} : list;
}

QVariantMap reviewSequence(const Runner &git,const QString &verb,const QVariantMap &target)
{
    auto ids=sequence(target);
    if (ids.first().isEmpty()) return {};
    check(ids.size()<=256,"Review at most 256 commits at a time.");
    for (const auto &id : ids) commitId(id);
    const auto rows=git.run(QStringList{"log","--no-walk=unsorted","--no-notes","--no-decorate",
                                      "--format=%H%x00%P%x00%s","-z"}+ids+QStringList{"--"}).split('\0');
    QStringList order;
    int parents=0;
    for (int i=0;i+2<rows.size();i+=3) {
        const auto id=QString::fromLatin1(rows[i]);
        const auto count=rows[i+1].isEmpty()?0:1+int(rows[i+1].count(' '));
        if (count>1) parents=parents?qMin(parents,count):count;
        order<<id+"   "+(count>1?"[merge] ":"")+QString::fromUtf8(rows[i+2]);
    }
    check(order.size()==ids.size(),"Review a sequence of distinct commits.");
    if (verb=="cherry-pick") std::reverse(order.begin(),order.end());
    return {{"order",order.join('\n')},{"mainlines",parents}};
}

QVariantMap resetImpact(const Runner &git,const QString &id)
{
    commitId(id);
    const auto changed=git.run({"diff","--name-only","--no-ext-diff","--no-renames","-z","HEAD",id,"--"});
    const auto dirty=git.run({"status","--porcelain=v1","--no-renames","--untracked-files=no","-z"});
    QSet<QByteArray> affected;
    for (const auto &path : changed.split('\0')) if (!path.isEmpty()) affected.insert(path);
    for (const auto &entry : dirty.split('\0')) if (entry.size()>3) affected.insert(entry.mid(3));
    // Hard reset is allowed to overwrite obstructing untracked paths, even
    // ignored ones. Require those files to be moved out of the way first.
    const auto untracked=git.run({"ls-files","--others","-z"},{},false,false,16*1024*1024);
    QSet<QByteArray> others;
    for (const auto &path : untracked.split('\0')) {
        if (path.isEmpty()) continue;
        others.insert(path);
        auto part=path;
        while (!part.isEmpty()) {
            check(!affected.contains(part),"Move untracked or ignored files obstructing the reset first.");
            const auto slash=part.lastIndexOf('/');
            if (slash<0) break;
            part.truncate(slash);
        }
    }
    QStringList files;
    QVariantMap stamps;
    for (const auto &path : affected) {
        check(path.isValidUtf8(),"A path cannot be previewed safely.");
        const auto name=localName(path);
        auto parent=path;
        while (parent.contains('/')) {
            parent.truncate(parent.lastIndexOf('/'));
            check(!others.contains(parent),"Move obstructing untracked files first.");
        }
        files<<name;
        stamps[name]=stamp(git.root,path);
    }
    files.sort();
    check(files.size()<=1000,"Too many paths for a hard reset review.");
    return {{"files",stamps},{"status",dirty},{"text",QString("Replace HEAD, index and working files with %1. Local edits will be lost.\n%2 affected paths\n")
           .arg(id.left(12)).arg(files.size())+files.join('\n')}};
}

QString preserving(const Runner &git,const Command &cmd,const QStringList &args)
{
    const auto mode=cmd.options.value("changes").toString();
    QString saved;
    if (mode=="Stash and reapply" || mode=="Leave stashed") {
        const auto previous=git.line({"rev-parse","-q","--verify","refs/stash"},true);
        git.saveStash(true,"Refspec before "+cmd.verb);
        saved=git.line({"rev-parse","-q","--verify","refs/stash"},true);
        check(!saved.isEmpty() && saved!=previous,"Could not identify the saved changes. Check Stashes.");
    }
    const auto recovery="Saved changes in stash "+saved.left(12)+". ";
    try { git.run(args); }
    catch (const std::exception &e) {
        if (saved.isEmpty()) throw;
        throw std::runtime_error(recovery.toStdString()+e.what());
    }
    if (saved.isEmpty()) return {};
    if (mode=="Leave stashed") return recovery;
    try {
        git.run({"stash","apply","--index",saved});
        if (git.line({"rev-parse","--verify","refs/stash"})!=saved)
            return "Restored edits. Kept the stash because its position changed.";
        git.run({"stash","drop","stash@{0}"});
    } catch (const std::exception &e) {
        throw std::runtime_error(cmd.verb.toStdString()+" completed. "+recovery.toStdString()+e.what());
    }
    return "Local changes restored.";
}
}

QVariantMap reviewIntegration(const Runner &git,const QString &verb,const QVariantMap &target)
{
    const auto id=target["id"].toString();
    if (verb=="cherry-pick" || verb=="revert") return reviewSequence(git,verb,target);
    if (verb=="hardReset") return resetImpact(git,id);
    if (id.isEmpty()) return {};
    commitId(id);
    const auto head=git.line({"rev-parse","--verify","HEAD"});
    const auto changes=git.run({"status","--porcelain=v1","-z","--no-renames","--untracked-files=all"});
    if (verb=="merge" && sequence(target).size()>1) {
        check(changes.isEmpty(),"Commit or stash local edits before merging multiple tips.");
        check(!sequence(target).contains(head),"Omit HEAD from the tips to merge.");
        auto review=reviewSequence(git,verb,target);
        review["text"]="Merge the selected tips together. Git skips redundant ancestors and stops on complex conflicts.";
        return review;
    }
    const auto files=git.run({"diff","--name-only","-z","--no-renames",head,id,"--"}).split('\0');
    QVariantMap stamps;
    QStringList overlaps;
    for (const auto &entry : changes.split('\0')) {
        if (entry.size()<4) continue;
        const auto path=entry.mid(3);
        if (files.contains(path)) overlaps<<QString::fromUtf8(path);
        stamps[QString::fromUtf8(path)]=stamp(git.root,path);
    }
    QString text=QString("%1 paths differ").arg(files.size()-1);
    if (!overlaps.isEmpty()) text+="\nLocal edits overlap:\n"+overlaps.mid(0,24).join('\n');
    if (verb=="rebase") text+="\nReplay "+git.line({"rev-list","--count",id+".."+head})+
        " commits from "+head.left(12)+" onto "+id.left(12);
    if (verb=="merge") {
        const auto common=git.line({"merge-base",head,id},true);
        text+=common==head ? "\nFast-forward possible. A fast-forward has no commit to pause before." :
              common==id ? "\nAlready merged." : "\nA merge commit is needed to join these histories.";
    }
    return {{"dirty",!changes.isEmpty()},{"status",changes},{"files",stamps},{"text",text}};
}

QString integrateChanges(const Runner &git,const Snapshot &state,const Command &cmd)
{
    const auto verb=cmd.verb;
    const auto target=state.info["target"].toMap();
    const auto &options=cmd.options;
    check(state.location.operation.isEmpty(),"Finish the operation already in progress.");
    if (verb=="cherry-pick" || verb=="revert") {
        auto expected=sequence(target);
        if (expected.first().isEmpty()) expected={cmd.value};
        auto order=options["order"].toString().split('\n',Qt::SkipEmptyParts);
        QStringList ids;
        for (const auto &row : order) ids<<row.simplified().section(' ',0,0);
        if (ids.isEmpty()) ids<<cmd.value;
        check(std::is_permutation(ids.begin(),ids.end(),expected.begin(),expected.end()),"Keep every reviewed commit exactly once.");
        for (const auto &id : ids) commitId(id);
        QStringList args{verb};
        if (verb=="revert") args<<"--no-edit";
        if (const int parents=state.info["mainlines"].toInt()) {
            const int n=options["mainline"].toInt();
            check(n>=1 && n<=parents,"Choose a mainline parent for the merge.");
            args<<"--mainline"<<QString::number(n);
        }
        // One native sequencer owns continuation, skip and abort across restarts.
        git.run(args+ids);
        return QString("%1 completed · %2 commits").arg(verb).arg(ids.size());
    }
    if (verb=="hardReset") {
        const auto id=target["id"].toString();
        auto expected=state.info; expected.remove("target");
        check(options["confirmLoss"].toBool() && resetImpact(git,id)==expected,
              "The files changed. Review the reset again.");
        checkLocation(git,state.location);
        git.run({"reset","--hard",id});
        return "Hard reset completed.";
    }
    const auto id=verb=="switch" ? cmd.extra : cmd.value;
    commitId(id);
    if (!target["id"].toString().isEmpty()) {
        auto expected=state.info; expected.remove("target");
        check(id==target["id"] && reviewIntegration(git,verb,target)==expected,
              "The reviewed worktree changed. Review local edits again.");
    }
    if (verb=="merge") {
        const auto policy=options["policy"].toString();
        QStringList args{"merge","--no-edit"};
        if (policy=="Fast-forward only") args<<"--ff-only";
        else if (policy=="Merge commit") args<<"--no-ff";
        else if (policy=="Squash") args<<"--squash";
        else args<<"--ff";
        if (options["pause"].toBool()) args<<"--no-commit";
        if (!cmd.message.isEmpty() && policy!="Squash") args<<"-m"<<cmd.message;
        if (target["fastForward"].toBool()) check(policy=="Fast-forward only","Use a fast-forward merge.");
        if (sequence(target).size()>1) {
            check(policy=="Merge commit","Merge the selected tips together.");
            git.run(args+sequence(target));
        } else git.run(args<<id);
    } else if (verb=="rebase") {
        return preserving(git,cmd,{"rebase","--no-autostash",id});
    } else if (verb=="switch") {
        check(!cmd.value.isEmpty() && !cmd.value.startsWith('-') &&
              git.line({"rev-parse","--verify","refs/heads/"+cmd.value})==id,"Branch changed. Refresh first.");
        return preserving(git,cmd,{"switch","--no-guess","--no-overwrite-ignore",cmd.value});
    } else return preserving(git,cmd,{"switch","--detach","--no-overwrite-ignore",id});
    return {};
}
}
