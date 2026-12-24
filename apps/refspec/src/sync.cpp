module;
#include <QFileInfo>
#include <QVariant>
#include <QRegularExpression>
#include <algorithm>
#include <functional>
#include <stdexcept>
#include <stop_token>

module refspec.git;
import :command_p;

namespace refspec {
namespace {
void check(bool ok,const char *reason)
{
    if (!ok) throw std::runtime_error(reason);
}

QString resolve(const Runner &git,const QString &ref)
{
    return git.line({"rev-parse","--verify","--quiet",ref},true);
}

QStringList eligibleRemotes(const Runner &git,QStringList remotes)
{
    const auto flags=git.run({"config","--type=bool","-z","--get-regexp",
        R"(^remote\..*\.(skipfetchall|skipdefaultupdate)$)"},{},false,true);
    QHash<QString,bool> skip;
    for (const auto &flag : flags.split('\0')) {
        if (flag.isEmpty()) continue;
        skip[QString::fromUtf8(flag).section('.',1,-2)]=flag.endsWith("\ntrue");
    }
    remotes.removeIf([&](const QString &name){return skip.value(name);});
    return remotes;
}

void readBranches(Snapshot &state,const Runner &git)
{
    QVariantList locals, tracking;
    auto remotes=state.remotes;
    // A remote name can contain slashes. Match the longest configured prefix.
    std::sort(remotes.begin(),remotes.end(),[](auto &a,auto &b){return a.size()>b.size();});
    const auto data=git.run({"for-each-ref","--sort=refname",
        "--format=%(refname)%00%(objectname)%00%(symref)%00%(upstream:remotename)%00%(upstream:remoteref)%00%(push:remotename)%00%(worktreepath)%00%(push:remoteref)%00%(push)",
        "refs/heads","refs/remotes"},{},false,false,32*1024*1024);
    for (const auto &record : data.split('\n')) {
        const auto f=record.split('\0');
        if (f.size()!=9 || !f[2].isEmpty()) continue;
        const auto ref=QString::fromUtf8(f[0]);
        const auto id=QString::fromLatin1(f[1]);
        state.syncTips[ref]=id;
        const auto name=ref.section('/',2);
        if (ref.startsWith("refs/heads/")) {
            const auto remote=QString::fromUtf8(f[3]);
            const auto upstream=QString::fromUtf8(f[4]).section('/',2);
            // Push can use a different remote and branch from the pull upstream.
            const auto pushRemote=QString::fromUtf8(f[5]);
            const auto trackingRef=QString::fromUtf8(f[8]);
            const auto prefix="refs/remotes/"+pushRemote+"/";
            const auto pushRef=QString::fromUtf8(f[7]);
            const auto publish=pushRef.startsWith("refs/heads/") ? pushRef.mid(11) :
                trackingRef.startsWith(prefix) ? trackingRef.mid(prefix.size()) : QString{};
            locals << QVariantMap{{"name",name},{"id",id},{"remote",remote},{"upstream",upstream},
                                  {"pushRemote",pushRemote},{"publish",publish},{"checkedOut",!f[6].isEmpty()}};
            if (ref==state.location.branch && !remote.isEmpty()) state.info["upstream"]=remote+"/"+upstream;
        } else {
            for (const auto &remote : remotes) {
                if (!name.startsWith(remote+"/")) continue;
                tracking << QVariantMap{{"remote",remote},{"name",name.mid(remote.size()+1)},{"id",id}};
                break;
            }
        }
    }
    state.info["locals"]=locals;
    state.info["tracking"]=tracking;
}

bool dirty(const Runner &git)
{
    return !git.run({"status","--porcelain=v1","-z","--no-renames","--untracked-files=normal",
                     "--ignore-submodules=all"}).isEmpty();
}

QString integrate(const Snapshot &state,const Command &cmd,const Runner &git)
{
    const auto &options=cmd.sync;
    check(state.location.operation.isEmpty(),"Finish the current operation before pulling.");
    check(!state.location.branch.isEmpty() && !state.location.head.isEmpty(),"Check out a branch with a commit first.");
    QStringList args{"pull","--progress","--no-autostash"};
    if (options.method=="rebase") args << "--rebase";
    else if (options.method=="merge") args << "--no-rebase" << "--ff";
    else {
        check(options.method.isEmpty() || options.method=="ff","Choose an integration method.");
        args << "--no-rebase" << "--ff-only";
    }
    args << cmd.value << "refs/heads/"+cmd.extra;
    const auto changes=options.changes;
    check(changes.isEmpty() || changes=="keep" || changes=="reapply" || changes=="stash",
          "Choose how to handle local changes.");
    // Never interrupt the local save/restore steps, even if Stop arrives in the middle.
    Runner local{git.root,{},true};
    QString saved;
    if (changes=="reapply" || changes=="stash") {
        check(state.info.value("dirty").toBool() && dirty(git),"Local changes changed. Review the pull again.");
        const auto previous=resolve(git,"refs/stash");
        if (git.progress) git.progress("Saving local changes…");
        local.saveStash(true,"Refspec before pull");
        saved=resolve(local,"refs/stash");
        check(!saved.isEmpty() && previous!=saved,"Could not identify the saved stash. Check Stashes before pulling.");
    }
    const auto recovery="Local changes saved in stash "+saved.left(12)+". ";
    try {
        if (!saved.isEmpty()) {
            check(resolve(local,"HEAD")==state.location.head &&
                  local.line({"symbolic-ref","-q","HEAD"},true)==state.location.branch,
                  "The checkout changed before pull.");
        }
        if (git.progress) git.progress("Pulling "+cmd.value+"/"+cmd.extra+"…");
        git.run(args,{},true);
    } catch (const std::exception &e) {
        if (saved.isEmpty()) throw;
        throw std::runtime_error(recovery.toStdString()+e.what());
    }
    if (!saved.isEmpty() && changes=="reapply") {
        if (git.progress) git.progress("Restoring local changes…");
        try {
            local.run({"stash","apply","--index",saved});
            // Another client may have pushed a newer stash during the transfer.
            if (resolve(local,"refs/stash")!=saved)
                return "Pulled and restored changes. Kept stash "+saved.left(12)+" because the stash list changed.";
            local.run({"stash","drop","stash@{0}"});
        } catch (const std::exception &e) {
            throw std::runtime_error("Pull completed. "+recovery.toStdString()+"Check the worktree before retrying. "+e.what());
        }
    }
    return "Pulled "+cmd.value+"/"+cmd.extra+(changes=="stash" ? ". "+recovery : QString{});
}
}

void readNetwork(Snapshot &state,const Runner &git,const QString &action)
{
    state.remotes=git.line({"remote"}).split('\n',Qt::SkipEmptyParts);
    state.info["remotes"]=state.remotes;
    if (action=="upstream") {
        if (!state.location.branch.isEmpty())
            state.info["upstream"]=git.line({"for-each-ref","--format=%(upstream:short)",state.location.branch});
        return;
    }
    state.remoteListing=git.run({"remote","-v"});
    state.fetchConfig=fetchConfig(git);
    state.info["action"]=action;
    QStringList addresses;
    const QByteArray suffix=action.startsWith("push") ? " (push)" : " (fetch)";
    for (const auto &line : state.remoteListing.split('\n')) {
        if (!line.endsWith(suffix)) continue;
        addresses << cleanMessage(QString::fromUtf8(line.chopped(suffix.size())).section('?',0,0));
    }
    state.info["addresses"]=addresses;
    if (action=="remote") {
        state.info["text"]=addresses.join('\n');
        return;
    }
    if (action=="pushTag") {
        const auto tags=git.run({"for-each-ref","--format=%(refname)%00%(objectname)","refs/tags"},{},false,false,16*1024*1024);
        for (const auto &line : tags.split('\n')) {
            const auto f=line.split('\0');
            if (f.size()==2) state.syncTips[QString::fromUtf8(f[0])]=QString::fromLatin1(f[1]);
        }
        return;
    }
    if (action=="fetch") state.info["eligible"]=eligibleRemotes(git,state.remotes);
    else if (!state.remotes.isEmpty()) {
        readBranches(state,git);
        if (action=="pull" && !state.location.branch.isEmpty()) state.info["dirty"]=dirty(git);
        if (action=="push") state.info["modules"]=QFileInfo::exists(git.root+"/.gitmodules");
    }
}

QString synchronize(const Snapshot &state,const Command &cmd,const Runner &git)
{
    check(!state.remotes.isEmpty(),"Add a remote before synchronizing.");
    check(state.info.value("action")==cmd.verb,"Review this operation first.");
    check(git.run({"remote","-v"})==state.remoteListing && fetchConfig(git)==state.fetchConfig,
          "Remotes changed. Review the destination before synchronizing.");
    const auto &opt=cmd.sync;
    const auto remote=cmd.value;
    check(cmd.allRemotes || (state.remotes.contains(remote) && !remote.startsWith('-')),"Select an existing remote.");
    const auto target=state.info.value("target").toMap();
    const auto id=target.value("id").toString();
    if (cmd.verb=="pushTag") {
        const auto tag="refs/tags/"+target.value("tag").toString();
        const auto object=state.syncTips.value(tag);
        check(!id.isEmpty() && !object.isEmpty() && resolve(git,tag)==object && resolve(git,tag+"^{}")==id,
              "The selected tag changed. Refresh before publishing.");
        const auto remotes=cmd.allRemotes ? state.remotes : QStringList{remote};
        QStringList published;
        for (const auto &name : remotes) {
            try {
                check(!name.startsWith('-'),"Select a valid remote.");
                git.run({"push","--progress","--no-follow-tags","--recurse-submodules=no",name,object+":"+tag},{},true);
                published<<name;
            } catch (const std::exception &e) {
                const auto prefix=published.isEmpty()?QString{}:"Published to "+published.join(", ")+". ";
                throw std::runtime_error((prefix+"Check "+name+" before retrying. "+e.what()).toStdString());
            }
        }
        return "Pushed "+tag.mid(10)+" → "+published.join(", ");
    }
    if (cmd.verb=="fetchInto") {
        const auto branch="refs/heads/"+target.value("into").toString();
        check(!id.isEmpty() && state.syncTips.value(branch)==id && resolve(git,branch)==id,
              "The destination moved. Refresh and review the branch.");
        check(git.line({"for-each-ref","--format=%(worktreepath)",branch}).isEmpty(),
              "This branch is checked out in a worktree.");
        const auto from="refs/heads/"+cmd.extra;
        git.run({"check-ref-format",from});
        check(state.syncTips.contains("refs/remotes/"+remote+"/"+cmd.extra),"Select a fetched branch.");
        git.run({"fetch","--progress","--no-tags","--no-prune","--no-recurse-submodules","--refmap=",
                 remote,from+":"+branch},{},true);
        return "Fetched "+remote+"/"+cmd.extra+" → "+branch.mid(11);
    }
    if (cmd.verb=="fetch") {
        QStringList args{"fetch","--progress"};
        args << (opt.noTags ? "--no-tags" : "--tags");
        if (opt.force) args << "--force";
        if (!cmd.allRemotes) {
            git.run(args << remote,{},true);
            return "Fetched "+remote;
        }
        const auto eligible=state.info.value("eligible").toStringList();
        check(!eligible.isEmpty(),"No remotes are enabled for Fetch All.");
        try { git.run(args << "--all",{},true); }
        catch (const std::exception &e) {
            throw std::runtime_error(std::string("Fetch incomplete. Some refs may have updated. ")+e.what());
        }
        return "Fetched "+eligible.join(", ");
    }
    check(!cmd.extra.isEmpty() && !cmd.extra.startsWith('-') && !cmd.extra.contains(QChar::Null),
          "Choose a valid remote branch.");
    const auto destination="refs/heads/"+cmd.extra;
    git.run({"check-ref-format",destination});
    const auto tracked="refs/remotes/"+remote+"/"+cmd.extra;
    const auto expected=state.syncTips.value(tracked);
    check(resolve(git,tracked)==expected,"The remote-tracking branch changed. Review it again.");
    if (cmd.verb=="pushRevision") {
        check(!expected.isEmpty(),"Fetch and select the destination first.");
        check(QRegularExpression("^(?:[0-9a-f]{40}|[0-9a-f]{64})$").match(id).hasMatch() &&
              resolve(git,id+"^{commit}")==id,"The selected commit is unavailable.");
        if (!opt.force) git.run({"merge-base","--is-ancestor",expected,id});
        // Even a fast-forward must stop when the reviewed remote tip has moved.
        git.run({"push","--progress","--no-follow-tags","--recurse-submodules=no",
                 "--force-with-lease="+destination+":"+expected,remote,id+":"+destination},{},true);
        return "Pushed "+id.left(12)+" → "+remote+"/"+cmd.extra;
    }
    if (cmd.verb=="pull") return integrate(state,cmd,git);

    const auto source=opt.source.isEmpty() ? state.location.branch : "refs/heads/"+opt.source;
    const auto tip=state.syncTips.value(source);
    check(!tip.isEmpty() && resolve(git,source)==tip,"The source branch changed. Review it again.");
    QStringList args{"push","--progress"};
    if (cmd.option) args << "--set-upstream";
    if (opt.allTags) args << "--tags";
    if (opt.noVerify) args << "--no-verify";
    args << (opt.checkModules ? "--recurse-submodules=check" : "--recurse-submodules=no");
    if (opt.force || opt.createBranch) {
        check(!opt.force || !expected.isEmpty(),"Fetch the destination before using force with lease.");
        check(!opt.createBranch || expected.isEmpty(),"This branch already exists. Select it in the destination list.");
        args << "--force-with-lease="+destination+":"+expected;
    }
    git.run(args << remote << source+":"+destination,{},true);
    return "Pushed "+source.mid(11)+" → "+remote+"/"+cmd.extra;
}
}
