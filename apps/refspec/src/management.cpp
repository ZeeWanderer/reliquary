module;
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QSaveFile>
#include <QRegularExpression>
#include <QVariant>
#include <QStandardPaths>
#include <stdexcept>
#include <stop_token>
#include <functional>

module refspec.git;
import :command_p;

namespace refspec {
namespace {
void check(bool condition,const char *why)
{
    if (!condition) throw std::runtime_error(why);
}

void checkName(const QString &value)
{
    check(!value.trimmed().isEmpty() && !value.startsWith('-') && !value.contains(QChar::Null) &&
          !value.contains('\n') && !value.contains('\r'),"Enter a valid name or address.");
}

const QStringList branches{"rename","branchDelete","branchDescription","fastForward","resetOther","setTracking"};
const QStringList remotes{"deleteRemoteBranch","remoteEdit","pushURL","remoteDelete","remotePrune"};
const QStringList modules{"moduleAdd","moduleURL","moduleLocalURL","moduleBranch","moduleMove","moduleUpdate","moduleDelete","moduleDeinit"};
const QStringList worktrees{"lockWorktree","unlockWorktree","workRemove","workPrune"};

QString stampOf(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}
}

namespace {
QString modulePath(const Runner &git,const QString &value,bool destination=false)
{
    auto path=localName(value.toUtf8());
    checkName(path);
    check(path!="." && !path.split('/').contains(".git"),"Use a path inside this worktree.");
    auto parent=git.root;
    for (const auto &part : path.split('/')) {
        parent+="/"+part;
        const QFileInfo dir(parent);
        check(!dir.isSymLink() && (!dir.exists() || dir.isDir()),"Submodule paths must use real directories.");
    }
    if (destination) check(!QFileInfo::exists(parent),"The destination already exists.");
    return path;
}

QVariantMap inspectModule(const Runner &git,const QString &verb,const QVariantMap &target)
{
    check(!QFileInfo(git.root+"/.gitmodules").isSymLink(),"Inspect the .gitmodules symlink separately.");
    QVariantMap result{{"management",verb},{"config",stamp(git.root,".gitmodules")}};
    if (verb=="moduleAdd") {
        result["text"]="Clone a repository into this project and stage the gitlink and .gitmodules.";
        return result;
    }
    const auto path=modulePath(git,target.value("path").toString());
    const auto link=git.run({"ls-files","--stage","-z","--",path});
    check(link.startsWith("160000 ") && link.count('\0')==1 && link.contains(" 0\t"),"Review the indexed submodule first.");
    result["link"]=link;
    const QStringList config{"config","--no-includes","--file",".gitmodules"};
    const auto records=git.run(config+QStringList{"--null","--get-regexp","^submodule\\..*\\.path$"});
    QString key;
    for (const auto &record : records.split('\0')) {
        const int end=record.indexOf('\n');
        if (end<0 || record.mid(end+1)!=path.toUtf8()) continue;
        check(key.isEmpty(),"Several submodules share this path.");
        key=QString::fromUtf8(record.left(end-4));
    }
    check(key.startsWith("submodule."),"No matching module registration.");
    const auto url=git.line(config+QStringList{"--get",key+"url"});
    const auto branch=git.line(config+QStringList{"--get",key+"branch"},true);
    result["branch"]=branch;
    result["url"]=url;
    result["text"]=path+"   "+QString::fromLatin1(link.mid(7,12))+"\n"+url+"\nBranch   "+(branch.isEmpty()?"Remote default":branch);
    if (verb=="moduleURL" || verb=="moduleLocalURL") {
        result["key"]=key+"url";
        const auto local=git.line({"config","--local","--get",key+"url"},true);
        result["local"]=local;
        result["text"]=path+"\nShared   "+safeOutput(url)+"\nLocal   "+(local.isEmpty()?"Not initialized":safeOutput(local));
        if (verb=="moduleLocalURL") {
            check(!local.isEmpty(),"Initialize this module before synchronizing its address.");
            auto resolved=url;
            if (url.startsWith("./") || url.startsWith("../")) {
                const auto current=git.line({"symbolic-ref","--quiet","--short","HEAD"},true);
                auto remote=git.line({"config","--get","branch."+current+".remote"},true);
                if (remote.isEmpty()) remote="origin";
                auto base=git.line({"config","--get","remote."+remote+".url"},true);
                if (base.isEmpty() || remote==".") base=git.root;
                // Normalize only the repository path, preserving URL schemes and SCP-style aliases.
                const auto scheme=base.indexOf("://");
                const auto split=scheme>=0 ? base.indexOf('/',scheme+3) :
                    (base.indexOf(':')>=0 && !base.left(base.indexOf(':')).contains('/') ? base.indexOf(':')+1 : 0);
                check(split>=0,"Cannot resolve the relative URL. Check the parent remote.");
                resolved=base.left(split)+QDir::cleanPath(base.mid(split)+"/"+url);
            }
            result["resolved"]=resolved;
            result["text"]=result["text"].toString()+"\nSync to   "+safeOutput(resolved);
        }
    }
    const auto dir=git.root+"/"+path;
    const QFileInfo marker(dir+"/.git");
    check(!marker.isSymLink(),"Inspect the module metadata first.");
    if (marker.exists()) {
        Runner child{dir,git.stop};
        const auto tip=child.line({"rev-parse","--verify","HEAD"});
        result["head"]=tip;
        if (verb=="moduleLocalURL") {
            result["childRemotes"]=child.run({"config","--local","--get-regexp","^remote\\..*\\.url$"},{},false,true);
            result["text"]=result["text"].toString()+"\nAlso update the checkout’s remote.";
        }
        if (verb=="moduleDelete" || verb=="moduleDeinit" || verb=="moduleMove" || verb=="moduleUpdate") {
            check(child.run({"status","--porcelain=v1","--ignored","--untracked-files=all","--ignore-submodules=none"}).isEmpty(),
                  "The submodule contains local, ignored or untracked changes.");
            if (verb=="moduleDelete" || verb=="moduleDeinit")
                check(link.mid(7,tip.size())==tip.toLatin1(),"Save the changed module revision before removal.");
        }
    } else if (QFileInfo::exists(dir)) {
        check(QDir(dir).isEmpty(QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot),
              "Inspect the existing folder before initializing this submodule.");
    }
    return result;
}

// A checkout may change a gitlink. Look only for initialized children at
// another revision. Never clone or initialize from an automatic follow-up.
QVariantMap pendingModules(const Runner &git)
{
    QVariantList checked;
    QStringList paths;
    const QFileInfo config(git.root+"/.gitmodules");
    if (config.isFile() && !config.isSymLink()) {
        const auto diff=git.run({"diff-files","--raw","-z","--no-renames","--ignore-submodules=dirty",
                                 "--diff-filter=M","--"}).split('\0');
        for (int i=0;i+1<diff.size();i+=2) {
            if (!diff.at(i).startsWith(":160000 160000 ")) continue;
            const auto path=localName(diff.at(i+1));
            const auto module=inspectModule(git,"moduleUpdate",{{"path",path}});
            if (!module.contains("head")) continue;
            paths<<path;
            checked<<module;
        }
    }
    return {{"management","moduleSync"},{"paths",paths},{"modules",checked},{"text",paths.join('\n')}};
}

QString updateModule(const Runner &git,const Command &cmd,const QString &path,const QVariantMap &review)
{
    const auto verb=cmd.verb;
    if (verb=="moduleAdd") {
        checkName(cmd.value);
        QStringList args{"submodule","add"};
        if (!cmd.message.isEmpty()) { checkName(cmd.message); args<<"-b"<<cmd.message; }
        git.run(args<<"--"<<cmd.value<<modulePath(git,cmd.extra,true),{},true);
    } else if (verb=="moduleURL") {
        checkName(cmd.value);
        git.run({"config","--file",".gitmodules",review["key"].toString(),cmd.value});
        return "Updated .gitmodules. Use Sync local URL to change this checkout.";
    } else if (verb=="moduleLocalURL") {
        git.run({"submodule","sync","--",path});
    } else if (verb=="moduleBranch") {
        QStringList args{"submodule","set-branch"};
        if (cmd.value.isEmpty()) args<<"--default";
        else { checkName(cmd.value); args<<"--branch"<<cmd.value; }
        git.run(args<<"--"<<path);
    } else if (verb=="moduleUpdate") {
        QStringList args{"submodule","update","--init","--checkout"};
        if (cmd.option) args<<"--recursive";
        git.run(args<<"--"<<path,{},true);
    } else if (verb=="moduleDeinit") git.run({"submodule","deinit","--",path});
    else if (verb=="moduleMove") git.run({"mv","--",path,modulePath(git,cmd.value,true)});
    else git.run({"rm","--",path});
    return "Updated submodule "+(path.isEmpty()?cmd.extra:path);
}
}

static QVariantMap reviewPatch(const Runner &git,const QVariantMap &target)
{
    const auto path=target.value("file").toString();
    QFile file(path);
    check(QFileInfo(path).isAbsolute() && QFileInfo(path).isFile() && file.open(QIODevice::ReadOnly),
          "Select a local patch file.");
    const auto bytes=file.read(16*1024*1024+1);
    check(!bytes.isEmpty() && bytes.size()<=16*1024*1024 && !file.error(),"Select a nonempty patch up to 16 MiB.");
    QStringList args{"apply"};
    const auto mode=target.value("destination").toString();
    if (mode=="Index") args<<"--cached";
    else if (mode=="Index and working tree") args<<"--index";
    else check(mode=="Working tree","Select a patch destination.");
    const auto whitespace=target.value("whitespace").toString();
    if (whitespace=="Fix") args<<"--whitespace=fix";
    if (whitespace=="Reject") args<<"--whitespace=error-all";
    if (target.value("threeWay").toBool()) {
        check(mode=="Index and working tree" &&
              git.run({"status","--porcelain=v1","--untracked-files=no"}).isEmpty(),
              "Three-way apply requires a clean index and tracked files. Commit or stash your edits first.");
        args<<"--3way";
    }
    const auto stat=QString::fromUtf8(git.run({"apply","--stat","--summary"},bytes));
    git.run(args+QStringList{"--check"},bytes);
    return {{"management","patchReview"},{"arguments",args},{"bytes",bytes},
            {"text",mode+" · "+whitespace+(args.contains("--3way") ?
               "\nThree-way merge. Resolve any conflicts in Local Changes, or restore the affected paths from HEAD.\n" :
               "\n")+stat}};
}

static QVariantMap reviewIgnore(const Runner &git,const QVariantMap &target)
{
    const auto path=localName(target.value("path").toString().toUtf8());
    const auto type=target.value("type").toString();
    const bool local=target.value("local").toBool();
    const auto name=local ? git.line({"rev-parse","--path-format=absolute","--git-path","info/exclude"}) :
                            git.root+"/.gitignore";
    const QFileInfo destination(name);
    check(!destination.isSymLink() && (!destination.exists() || destination.isFile()) &&
          QFileInfo(destination.absolutePath()).canonicalFilePath()==destination.absolutePath(),
          "The ignore destination is not a regular local file.");
    check(git.run({"ls-files","--others","--exclude-standard","-z","--",path})==path.toUtf8()+'\0',
          "The path is no longer an untracked file.");
    QString rule;
    if (type=="Pattern") rule=target.value("pattern").toString();
    else {
        const bool directory=type=="Directory";
        check(!directory || path.contains('/'),"Select a file inside a directory.");
        rule="/";
        const auto literal=directory ? path.section('/',0,-2) : path;
        for (auto c : literal) {
            if (QStringLiteral("\\*?[] ").contains(c)) rule+='\\';
            rule+=c;
        }
        if (directory) rule+='/';
    }
    check(!rule.trimmed().isEmpty() && !rule.startsWith('#') && !rule.startsWith('!') &&
          !rule.contains('\n') && !rule.contains('\r') && !rule.contains(QChar::Null),
          "Enter one positive ignore rule.");
    const auto matches=git.run({"ls-files","--others","--ignored","-z","--exclude="+rule});
    const auto list=matches.split('\0');
    check(list.contains(path.toUtf8()),"This rule does not match the selected path.");
    QStringList preview;
    for (int i=0;i<qMin(20,list.size()-1);++i) preview << QString::fromUtf8(list[i]);
    const auto fileStamp=stamp(destination.absolutePath(),destination.fileName().toUtf8());
    return {{"management","ignoreReview"},{"rule",rule},{"destination",name},{"stamp",fileStamp},
            {"text",name+"\n"+rule+QString("\n%1 matching untracked paths\n").arg(list.size()-1)+
                    preview.join('\n')+(list.size()>21 ? "\n…" : "")},{"matches",stampOf(matches)}};
}

QString Flow::prefix(const QString &kind) const
{
    if (kind=="feature") return feature;
    if (kind=="release") return release;
    if (kind=="hotfix") return hotfix;
    return {};
}

QString Flow::family(const QString &branch) const
{
    if (program.isEmpty() || production.isEmpty() || development.isEmpty() ||
        branch==production || branch==development) return {};
    for (const auto &kind : QStringList{"feature","release","hotfix"}) {
        const auto start=prefix(kind);
        if (!start.isEmpty() && branch.startsWith(start) && branch.size()>start.size()) return kind;
    }
    return {};
}

Flow configuredFlow(const Runner &git)
{
    Flow flow;
    flow.program=QStandardPaths::findExecutable("git-flow");
    if (flow.program.isEmpty()) return {};
    const auto data=git.run({"config","--null","--get-regexp",R"(^gitflow\.)"},{},false,true);
    QVariantMap config;
    for (const auto &line : data.split('\0')) {
        const int at=line.indexOf('\n');
        if (at>0) config[QString::fromUtf8(line.left(at))]=QString::fromUtf8(line.mid(at+1));
    }
    flow.production=config["gitflow.branch.master"].toString();
    flow.development=config["gitflow.branch.develop"].toString();
    const bool next=config["gitflow.initialized"].toBool();
    if (next) {
        for (const auto &key : config.keys()) {
            if (!key.startsWith("gitflow.branch.") || !key.endsWith(".type") || config[key]!="base") continue;
            const auto branch=key.sliced(15,key.size()-20);
            if (config.contains("gitflow.branch."+branch+".parent")) flow.development=branch;
            else flow.production=branch;
        }
    }
    const auto prefix=[&](const QString &kind) {
        if (next && config.contains("gitflow.branch."+kind+".prefix"))
            return config.value("gitflow.branch."+kind+".prefix").toString();
        return config.value("gitflow.prefix."+kind).toString();
    };
    flow.feature=prefix("feature");
    flow.release=prefix("release");
    flow.hotfix=prefix("hotfix");
    return flow;
}

QVariantMap inspectTarget(const Runner &git,const QString &verb,const QVariantMap &target)
{
    QVariantMap info{{"management",verb}};
    const auto id=target.value("id").toString();
    if (verb=="interactive" || verb=="reword" || verb=="dropCommit") {
        auto review=reviewReplay(git,verb,id);
        const auto mode=target["mode"].toString();
        if (verb=="interactive" && !mode.isEmpty()) {
            const int row=mode=="edit" ? 0 : 1;
            check((mode=="edit" || mode=="squash" || mode=="fixup") &&
                  review["ids"].toStringList().size()>row && review["ids"].toStringList().at(row)==target["change"],
                  "Review the selected commit and its parent again.");
            auto plan=review["plan"].toString().split('\n');
            plan[row].replace(0,4,mode);
            review["plan"]=plan.join('\n');
        }
        return review;
    }
    if (verb=="merge" || verb=="rebase" || verb=="hardReset" ||
        verb=="cherry-pick" || verb=="revert" || ((verb=="switch" || verb=="detach") && !id.isEmpty()))
        return reviewIntegration(git,verb,target);
    if (verb=="lfs" || verb=="lfsReview" || verb=="lfsLocks") return reviewLfs(git,verb,target);
    if (verb=="patchReview") return reviewPatch(git,target);
    if (verb=="ignoreReview") return reviewIgnore(git,target);
    if (verb=="moduleSync") return pendingModules(git);
    if (modules.contains(verb)) return inspectModule(git,verb,target);
    if (verb=="hiddenPaths") {
        QStringList paths;
        for (const auto &entry : git.run({"ls-files","-v","-z"},{},false,false,32*1024*1024).split('\0'))
            if (!entry.isEmpty() && entry[0]=='h' && entry.isValidUtf8()) paths<<QString::fromUtf8(entry.mid(2));
        info["paths"]=paths;
    } else if (verb=="hideFile" || verb=="showFile") {
        const auto path=localName(target.value("path").toString().toUtf8());
        const auto mark=git.run({"ls-files","-v","-z","--",path});
        check(mark==QByteArray(verb=="hideFile"?"H ":"h ")+path.toUtf8()+'\0',"Select one tracked file and review its current flag.");
        info["stamp"]=stamp(git.root,path.toUtf8());
        info["text"]=path+(verb=="hideFile" ? "\nGit will assume this tracked file is unchanged. Local edits may disappear from status. Undo this in Changes → Assumed unchanged." :
                     "\nRemove the assume-unchanged flag. Git will inspect this file again.");
    } else if (verb=="cleanup") {
        info["text"]="Run Git garbage collection with the configured expiry policy. Unreachable objects may expire.\n"+
                     git.line({"count-objects","-vH"});
    } else if (verb=="stashFileApply") {
        const auto path=localName(target.value("path").toString().toUtf8());
        const int number=target.value("number").toInt();
        check(number>=0 && git.line({"rev-parse","--verify",QString("stash@{%1}").arg(number)})==id,
              "Stash order changed. Refresh and review the saved path.");
        const auto base=git.line({"rev-parse",id+"^1"});
        QStringList args{"diff-tree","-r","-p","--binary","--full-index","--no-renames","--no-commit-id",
                         "--no-ext-diff","--no-textconv","--src-prefix=a/","--dst-prefix=b/"};
        auto patch=git.run(args+QStringList{base,id,"--",path});
        if (patch.isEmpty()) patch=git.run(args+QStringList{"--root",id+"^3","--",path});
        check(!patch.isEmpty(),"There is no saved patch for this path.");
        git.run({"apply","--check","--whitespace=nowarn"},patch);
        info["stamp"]=stamp(git.root,path.toUtf8());
        info["patch"]=patch;
        info["text"]="Apply saved changes to "+path+" without staging or dropping the stash.";
    } else if (verb=="restoreFile") {
        const auto path=localName(target.value("path").toString().toUtf8());
        check(!path.contains(QChar::Null) && path!="." && !path.split('/').contains(".git"),"Invalid file path.");
        check(QRegularExpression("^(?:[0-9a-f]{40}|[0-9a-f]{64})$").match(id).hasMatch(),"Select a revision.");
        const auto file=QDir(git.root).filePath(path);
        for (auto parent=QFileInfo(file).path(); parent!=git.root; parent=QFileInfo(parent).path()) {
            const QFileInfo dir(parent);
            check(parent!="/" && !dir.isSymLink() && (!dir.exists() || dir.isDir()),"A parent path is not a local directory.");
        }
        const QFileInfo current(file);
        check(!current.isSymLink() && (!current.exists() || current.isFile()),"Restore requires a regular file.");
        auto sourceId=id;
        if (target.contains("number")) {
            const auto ref=QString("stash@{%1}").arg(target.value("number").toInt());
            check(git.line({"rev-parse","--verify",ref})==id,"Stash order changed. Review the file again.");
            if (git.run({"ls-tree","-z",id,"--",path}).isEmpty())
                sourceId=git.line({"rev-parse","--verify",id+"^3"});
        }
        info["source"]=sourceId;
        const auto source=git.run({"ls-tree","-z",sourceId,"--",path});
        check(source.startsWith("100") && source.count('\0')==1,"Select a regular file in the source revision.");
        const auto entry=git.run({"ls-files","--stage","-z","--",path});
        check(entry.isEmpty() || (entry.startsWith("100") && entry.count('\0')==1 && entry.contains(" 0\t")),
              "Resolve conflicts or inspect the index first.");
        check(!entry.isEmpty() || !current.exists(),"Move the untracked file before restoring this path.");
        info["stamp"]=stamp(git.root,path.toUtf8());
        info["index"]=entry;
        info["text"]=id.left(12)+"   →   "+path+(current.exists() ?
            "\nReplace the working file, including any local edits. The index stays unchanged." :
            "\nWrite this file to the working tree. The index stays unchanged.");
    } else if (verb=="containing") {
        check(QRegularExpression("^(?:[0-9a-f]{40}|[0-9a-f]{64})$").match(id).hasMatch(),"Select a revision.");
        const auto refs=git.run({"for-each-ref","--contains="+id,"--format=%(refname:short)",
                                 "refs/heads","refs/remotes","refs/tags"});
        info["text"]=id.left(12);
        info["refs"]=QString::fromUtf8(refs).split('\n',Qt::SkipEmptyParts);
    } else if (verb=="finishFlow") {
        const auto branch=target["branch"].toString();
        const auto flow=configuredFlow(git);
        const auto kind=flow.family(branch);
        check(!kind.isEmpty(),"Review the configured Git Flow branch again.");
        const auto suffix=branch.mid(flow.prefix(kind).size());
        checkName(suffix);
        check(git.line({"rev-parse","--verify","refs/heads/"+branch})==id,"The branch moved. Refresh and review it.");
        check(identify(git).operation.isEmpty() && git.run({"status","--porcelain=v1","-z"}).isEmpty(),
              "Finish the current operation and commit or stash edits first.");
        QStringList bases{flow.development};
        if (kind!="feature") bases.prepend(flow.production);
        QString text="Finish "+branch+" at "+id.left(12);
        for (const auto &base : bases) {
            const auto tip=git.line({"rev-parse","--verify","refs/heads/"+base});
            text+="\nInto "+base+"   "+tip.left(12);
        }
        const auto refs=git.run({"for-each-ref","--format=%(refname)%00%(objectname)%00%(worktreepath)","refs/heads","refs/tags"});
        info["stamp"]=stampOf(refs+'\0'+git.run({"config","--null","--get-regexp",R"(^gitflow\.)"}));
        info["program"]=flow.program;
        info["kind"]=kind;
        info["suffix"]=suffix;
        info["text"]=text+"\nGit Flow may switch branches, write tags and delete the source branch. If it stops, check the resulting refs before retrying.";
    } else if (branches.contains(verb)) {
        const auto branch=target.value("branch").toString();
        checkName(branch);
        const auto ref="refs/heads/"+branch;
        git.run({"check-ref-format",ref});
        const auto fields=git.line({"for-each-ref","--format=%(objectname)%00%(upstream)%00%(worktreepath)",ref}).split(QChar::Null);
        check(!id.isEmpty() && fields.size()==3 && fields.first()==id,"The branch moved. Refresh and review it.");
        const auto upstream=fields[1];
        const bool here=git.line({"symbolic-ref","--quiet","HEAD"},true)==ref;
        check(fields[2].isEmpty() || (here && verb=="rename") || verb=="setTracking" || verb=="branchDescription",
              "The branch is checked out in a worktree.");
        info["text"]=branch+"   "+id.left(12)+(upstream.isEmpty() ? QString{} : "\nTracking "+upstream);
        info["upstream"]=upstream;
        if (verb=="branchDescription")
            info["initial"]=git.line({"config","--local","--get","branch."+branch+".description"},true);
        if (verb=="setTracking")
            info["options"]=git.line({"for-each-ref","--format=%(refname)","refs/remotes"}).split('\n',Qt::SkipEmptyParts);
        if (verb=="fastForward") {
            check(!upstream.isEmpty(),"Set an upstream first.");
            const auto tip=git.line({"rev-parse","--verify",upstream+"^{commit}"});
            check(tip!=id,"The branch is already up to date.");
            check(git.line({"merge-base",id,tip},true)==id,"This update would not fast-forward.");
            info["tip"]=tip;
            info["text"]=info["text"].toString()+"\n→ "+upstream+"   "+tip.left(12);
        }
        if (verb=="resetOther") {
            const auto tip=target.value("tip").toString();
            if (!tip.isEmpty()) {
                check(QRegularExpression("^(?:[0-9a-f]{40}|[0-9a-f]{64})$").match(tip).hasMatch() &&
                      git.line({"rev-parse","--verify",tip+"^{commit}"})==tip,"Select a commit.");
                const auto refName=target.value("tipRef").toString();
                if (!refName.isEmpty())
                    check(refName.startsWith("refs/") && git.line({"rev-parse","--verify",refName+"^{}"})==tip,
                          "Destination moved. Select it again.");
                info["tip"]=tip;
                info["text"]=info["text"].toString()+"\n→ "+refName+"   "+tip.left(12);
            }
        }
    } else if (verb=="deleteTag") {
        const auto ref="refs/tags/"+target.value("tag").toString();
        git.run({"check-ref-format",ref});
        check(!id.isEmpty() && git.line({"rev-parse","--verify",ref+"^{}"})==id,"The tag changed. Refresh first.");
        info["object"]=git.line({"rev-parse","--verify",ref});
        info["text"]=ref.mid(10)+"   "+id.left(12)+"\nOnly the local tag will be removed.";
    } else if (remotes.contains(verb)) {
        const auto name=target.value("remote").toString();
        checkName(name);
        check(git.line({"remote"}).split('\n').contains(name),"The remote is no longer available.");
        const auto fetch=git.run({"remote","get-url","--all",name});
        const auto push=git.run({"remote","get-url","--push","--all",name});
        const auto refs=git.run({"for-each-ref","--format=%(refname)%09%(objectname)","refs/remotes/"+name+"/"});
        info["stamp"]=stampOf(fetch+'\0'+push+'\0'+fetchConfig(git)+'\0'+refs);
        auto text=name+"\nFetch   "+cleanMessage(QString::fromUtf8(fetch))+"\nPush   "+cleanMessage(QString::fromUtf8(push));
        if (verb=="deleteRemoteBranch") {
            const auto branch=target["branch"].toString();
            checkName(branch);
            git.run({"check-ref-format","refs/heads/"+branch});
            check(push.trimmed().split('\n').size()==1 && !push.trimmed().isEmpty() &&
                  git.line({"config","--bool","--get","remote."+name+".mirror"},true)!="true",
                  "Choose a non-mirror remote with one push destination.");
            check(!id.isEmpty() && git.line({"rev-parse","--verify","refs/remotes/"+name+"/"+branch})==id,
                  "The remote branch changed. Fetch and review again.");
            text="Delete "+name+"/"+branch+" at "+id+" on the server.\n"+text+
                 "\nLocal branches will be kept. Git will reject a changed server tip.";
        }
        if (verb=="remoteDelete") text+="\nRemoving this remote also removes its local tracking refs.\n"+QString::fromUtf8(refs);
        if (verb=="remotePrune") {
            const auto dry=git.run({"remote","prune","--dry-run",name},{},true);
            check(!dry.trimmed().isEmpty(),"No stale tracking references were found.");
            info["candidates"]=stampOf(dry);
            text+="\n"+cleanMessage(QString::fromUtf8(dry));
        }
        if (verb=="pushURL" || verb=="remoteEdit") {
            for (const auto &key : {QString("url"),QString("pushurl")}) {
                const auto bytes=git.run({"config","--local","--get-all","-z","remote."+name+"."+key},{},false,true);
                QStringList urls;
                for (const auto &raw : bytes.split('\0')) {
                    if (raw.isEmpty()) continue;
                    const auto value=QString::fromUtf8(raw);
                    check(cleanMessage(value)==value && !value.contains('\n') && !value.contains('\r'),
                          "Edit credential-bearing URLs in Git configuration.");
                    urls<<value;
                }
                info[key]=urls.join('\n');
            }
            const auto config=git.line({"config","--get-regexp",R"(^branch\..*\.(remote|pushremote|merge)$)"},true);
            info["branchConfig"]=stampOf(config.toUtf8());
            const auto branches=git.line({"for-each-ref","--format=%(refname:short)   %(upstream:short)","refs/heads"});
            const auto tracked=branches.split('\n').filter("   "+name+"/");
            if (!tracked.isEmpty()) text+="\nTracking branches\n"+tracked.join('\n');
        }
        info["text"]=text;
    } else if (worktrees.contains(verb)) {
        const auto raw=git.run({"worktree","list","--porcelain","-z"});
        info["stamp"]=stampOf(raw);
        if (verb=="workPrune") {
            auto expiry=git.line({"config","--get","gc.worktreePruneExpire"},true);
            if (expiry.isEmpty()) expiry="3 months ago";
            info["expiry"]=expiry;
            const auto dry=git.line({"worktree","prune","--dry-run","--verbose","--expire="+expiry});
            check(!dry.isEmpty(),"No expired worktree records.");
            info["text"]="Missing checkouts · expire "+expiry+"\n"+dry;
        } else {
            const auto path=target.value("path").toString();
            check(!path.isEmpty() && path!=git.root && QFileInfo(path).canonicalFilePath()==path,
                  "Select another available worktree.");
            const auto start=raw.indexOf("worktree "+path.toUtf8()+'\0');
            check(start>0 && raw[start-1]=='\0',"Select a linked worktree.");
            const auto row=raw.mid(start,raw.indexOf(QByteArray("\0\0",2),start)-start);
            const bool locked=row.contains(QByteArray("\0locked",7));
            check(locked==(verb=="unlockWorktree"),"Check the worktree lock and refresh.");
            if (verb=="workRemove") {
                const Runner linked{path,git.stop};
                check(linked.run({"status","--porcelain=v1","-z","--ignored","--untracked-files=all",
                                  "--ignore-submodules=none"}).isEmpty(),
                      "Worktree contains changes, ignored or untracked files. Review them before removal.");
            }
            info["text"]=QString::fromUtf8(row).replace(QChar::Null,'\n');
        }
    } else return {};
    return info;
}

QString manage(const Runner &git,const Snapshot &state,const Command &cmd)
{
    const auto verb=cmd.verb;
    auto expected=state.info;
    const auto target=expected.take("target").toMap();
    if (verb=="lfsReview") return applyLfs(git,expected,target);
    check(inspectTarget(git,verb,target)==expected,"The reviewed target changed. Refresh before continuing.");
    const auto branch=target.value("branch").toString();
    const auto name=target.value("remote").toString();
    const auto id=target.value("id").toString();
    const auto path=target.value("path").toString();
    if (verb=="interactive" || verb=="reword" || verb=="dropCommit") return replay(git,expected,cmd);
    if (verb=="finishFlow") {
        QStringList args{expected["kind"].toString(),"finish"};
        for (const auto &key : QStringList{"rebase","squash","keep"})
            if (cmd.options[key].toBool()) args<<"--"+key;
        args<<expected["suffix"].toString();
        invoke(git.root,expected["program"].toString(),args,{},git.stop,4*1024*1024,120000);
        return "Finished "+branch+".";
    }
    if (verb=="patchReview") {
        git.run(expected["arguments"].toStringList(),expected["bytes"].toByteArray());
        return "Patch applied.";
    }
    if (verb=="ignoreReview") {
        const auto destination=expected["destination"].toString();
        QFile existing(destination);
        QByteArray contents;
        if (existing.exists()) {
            check(existing.open(QIODevice::ReadOnly) && existing.size()<=4*1024*1024,"Cannot read the ignore file.");
            contents=existing.readAll();
            check(!existing.error(),"Cannot read the ignore file.");
        }
        if (!contents.isEmpty() && !contents.endsWith('\n')) contents+='\n';
        contents+=expected["rule"].toString().toUtf8()+'\n';
        QSaveFile output(destination);
        const QFileInfo file(destination);
        check(output.open(QIODevice::WriteOnly) && output.write(contents)==contents.size() &&
              stamp(file.absolutePath(),file.fileName().toUtf8())==expected["stamp"].toByteArray() &&
              output.commit(),"Could not update the reviewed ignore file.");
        return "Ignore rule added.";
    }
    if (verb=="moduleSync") {
        const auto paths=expected["paths"].toStringList();
        check(!paths.isEmpty(),"No submodules need updating.");
        QStringList args{"submodule","update","--checkout"};
        if (cmd.option) args<<"--recursive";
        args<<"--";
        git.run(args+paths,{},true);
        return "Updated "+paths.join(", ");
    }
    if (modules.contains(verb)) return updateModule(git,cmd,path,expected);
    if (verb=="hideFile" || verb=="showFile") {
        git.run({"update-index",verb=="hideFile"?"--assume-unchanged":"--no-assume-unchanged","--",path});
        return "Updated index flag for "+path;
    }
    if (verb=="cleanup") {
        git.run({"gc"});
        return git.line({"count-objects","-vH"});
    }
    if (verb=="stashFileApply") {
        git.run({"apply","--whitespace=nowarn"},expected["patch"].toByteArray());
        return "Applied saved changes to "+path;
    } else if (verb=="restoreFile") {
        git.run({"restore","--worktree","--source="+expected["source"].toString(),"--",path});
        return "Restored "+path+" from "+id.left(12)+".";
    } else if (verb=="rename") {
        checkName(cmd.value);
        git.run({"check-ref-format","--branch",cmd.value});
        git.run({"branch","-m",branch,cmd.value});
    } else if (verb=="branchDelete") {
        git.run({"branch","--delete",branch});
    } else if (verb=="branchDescription") {
        const auto key="branch."+branch+".description";
        if (cmd.value.isEmpty() && !expected.value("initial").toString().isEmpty()) git.run({"config","--local","--unset",key});
        else git.run({"config","--local",key,cmd.value});
    } else if (verb=="setTracking") {
        if (cmd.option) git.run({"branch","--unset-upstream",branch});
        else {
            check(expected.value("options").toStringList().contains(cmd.value),"Choose a fetched branch.");
            git.run({"branch","--set-upstream-to="+cmd.value,branch});
        }
    } else if (verb=="fastForward" || verb=="resetOther") {
        check(!expected.value("tip").toString().isEmpty(),"Review the new tip before updating the branch.");
        git.run({"update-ref","-m","Refspec "+verb,"refs/heads/"+branch,expected.value("tip").toString(),id});
    } else if (verb=="deleteTag") {
        git.run({"update-ref","-d","refs/tags/"+target.value("tag").toString(),expected.value("object").toString()});
    } else if (verb=="deleteRemoteBranch") {
        const auto ref="refs/heads/"+branch;
        git.run({"push","--no-follow-tags","--recurse-submodules=no","--force-with-lease="+ref+":"+id,"--",name,":"+ref},{},true);
        return "Deleted "+name+"/"+branch+".";
    } else if (verb=="remoteDelete") git.run({"remote","remove",name});
    else if (verb=="remotePrune") git.run({"remote","prune",name},{},true);
    else if (verb=="pushURL" || verb=="remoteEdit") {
        const auto renamed=cmd.options.value("name",name).toString();
        checkName(renamed);
        git.run({"check-ref-format","refs/remotes/"+renamed+"/HEAD"});
        const auto urls=verb=="remoteEdit" ? cmd.value : expected.value("url").toString();
        const auto push=verb=="pushURL" ? cmd.value : cmd.options.value("push",expected["pushurl"]).toString();
        check(!urls.trimmed().isEmpty(),"Keep at least one fetch URL.");
        for (const auto &value : (urls+'\n'+push).split('\n',Qt::SkipEmptyParts)) {
            checkName(value);
            check(cleanMessage(value)==value,"Use a credential helper instead of embedding credentials.");
        }
        if (renamed!=name) git.run({"remote","rename",name,renamed});
        auto replace=[&](const QString &field,const QString &text) {
            if (text==expected[field].toString()) return;
            const auto key="remote."+renamed+"."+field;
            auto list=text.split('\n',Qt::SkipEmptyParts);
            if (list.isEmpty()) git.run({"config","--local","--unset-all",key});
            else {
                git.run({"config","--local","--replace-all",key,list.takeFirst()});
                for (const auto &url : list) git.run({"config","--local","--add",key,url});
            }
        };
        replace("url",urls);
        replace("pushurl",push);
    } else if (verb=="workPrune") git.run({"worktree","prune","--verbose","--expire="+expected["expiry"].toString()});
    else if (verb=="workRemove") git.run({"worktree","remove","--",path});
    else if (verb=="lockWorktree") {
        QStringList args{"worktree","lock"};
        if (!cmd.value.isEmpty()) args<<"--reason"<<cmd.value;
        git.run(args<<"--"<<path);
    } else if (verb=="unlockWorktree") git.run({"worktree","unlock","--",path});
    else throw std::runtime_error("Unknown management operation.");
    if (verb=="workPrune") return "Expired registrations pruned.";
    return "Updated "+(branches.contains(verb)?branch:remotes.contains(verb)?name:verb=="deleteTag"?target.value("tag").toString():path);
}
}
