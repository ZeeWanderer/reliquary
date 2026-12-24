module;
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QVariant>
#include <stdexcept>
#include <stop_token>
#include <functional>

module refspec.git;
import :command_p;

namespace refspec {
namespace {
void require(bool value, const char *message)
{
    if (!value) throw std::runtime_error(message);
}

QString argument(const QString &value)
{
    require(!value.isEmpty() && !value.startsWith('-') && !value.contains(QChar::Null),
            "Enter a value that does not start with a dash.");
    return value;
}

QByteArray selectedPatch(const Command &cmd, bool reverse)
{
    const auto lines = cmd.patch.split('\n');
    QSet<int> chosen;
    for (const auto &value : cmd.selection) chosen.insert(value.toInt());
    QByteArray header, body, output, marker;
    int row = -1, hunk = -1;
    bool changed = false;
    auto flush = [&] {
        if (changed) output += marker + body;
        body.clear();
        changed = false;
    };
    for (const auto &line : lines) {
        if (line.isEmpty()) continue;
        if (line.startsWith("@@ ")) {
            flush();
            ++hunk;
            marker = line+'\n';
        }
        if (hunk<0) {
            require(!line.contains(" mode ") && !line.startsWith("new file") && !line.startsWith("deleted file"),
                    "Use a whole-file action for this file type or mode change.");
            if (!line.startsWith("index ")) header += line+'\n';
            continue;
        }
        ++row;
        if (line.startsWith("@@ ")) continue;
        if (chosen.isEmpty() && hunk!=cmd.hunk) continue;
        if (line.startsWith('\\') && !chosen.isEmpty())
            throw std::runtime_error("Select the whole hunk to preserve the final newline.");
        if (line[0]=='+' || line[0]=='-') {
            if (chosen.isEmpty() || chosen.contains(row)) changed = true;
            else {
                // The unselected source line remains context. An unselected
                // destination line does not exist in the partial result.
                if (line[0]==(reverse ? '-' : '+')) continue;
                body += ' '+line.mid(1)+'\n';
                continue;
            }
        }
        body += line+'\n';
    }
    flush();
    require(!output.isEmpty(),"Choose a hunk or at least one changed line.");
    return header+output;
}

void verifyEntry(const Runner &git, const Entry &entry)
{
    require(entry.staged || stamp(git.root,entry.path)==entry.stamp,
            "The selected file changed. Refresh and review it before proceeding.");
}

void updateIndex(const Runner &git, const Snapshot &state, const Command &cmd)
{
    const bool stage = cmd.verb.startsWith("stage");
    QByteArray paths;
    const bool all = cmd.verb.endsWith("All");
    QSet<int> selected;
    if (!cmd.paths.isEmpty()) {
        require(!all && cmd.hunk<0 && cmd.selection.isEmpty(),"Choose whole paths or lines.");
        for (const auto &value : cmd.paths) {
            bool valid=false;
            const int index=value.toInt(&valid);
            require(valid && index>=0 && index<state.entries.size() && !state.entries[index].conflict,
                    "The selection changed. Review it again.");
            selected.insert(index);
        }
    } else if (!all) {
        require(cmd.file>=0 && cmd.file<state.entries.size(),"Select a file.");
        selected.insert(cmd.file);
    }
    for (int i=0;i<state.entries.size();++i) {
        const auto &entry = state.entries.at(i);
        if ((all && (entry.conflict || entry.staged==stage)) || (!all && !selected.contains(i))) continue;
        require(entry.staged!=stage,"This file is in the other group.");
        require(!entry.path.endsWith('/'),"Review the nested repository separately.");
        verifyEntry(git,entry);
        if (entry.conflict) require(cmd.option,"Review and explicitly mark this path resolved.");
        if (!all && (cmd.hunk>=0 || !cmd.selection.isEmpty())) {
            require(!cmd.diff.filtered(),"Turn off whitespace filters before applying partial changes.");
            require(entry.status=="M" && !cmd.patch.isEmpty() && cmd.patch==localDiff(git,entry,cmd.diff),
                    "The patch changed. Refresh and select the current hunk.");
            const auto bytes = selectedPatch(cmd,!stage);
            QStringList args{"apply","--cached","--whitespace=nowarn","--recount"};
            if (!stage) args << "--reverse";
            checkLocation(git,state.location);
            git.run(args,bytes);
            return;
        }
        paths += entry.path + '\0';
    }
    require(!paths.isEmpty(),"No matching changes.");
    QStringList args;
    if (stage) args << "add" << "--all";
    else if (state.location.head.isEmpty()) args << "rm" << "--cached";
    else args << "restore" << "--staged";
    checkLocation(git,state.location);
    git.run(args << "--pathspec-from-file=-" << "--pathspec-file-nul",paths);
}

void saveResolution(const Runner &git,const Entry &entry,const QByteArray &bytes)
{
    const auto name = localName(entry.path);
    const auto path = QDir(git.root).filePath(name);
    const QFileInfo info(path);
    require(entry.conflict && !info.isSymLink() && info.dir().canonicalPath()==info.absolutePath() &&
            (!info.exists() || info.isFile()),"Cannot save a resolution over this file.");
    verifyEntry(git,entry);
    QSaveFile output(path);
    require(output.open(QIODevice::WriteOnly) && output.write(bytes)==bytes.size(),"Could not save the resolution.");
    verifyEntry(git,entry);
    require(output.commit(),"Could not replace the working file.");
}

void mergeExternal(const Runner &git,const Location &location,const Entry &entry,const Command &cmd)
{
    const auto file=localName(entry.path);
    const auto program=QFileInfo(cmd.extra);
    require(program.isAbsolute() && program.isExecutable() && program.isFile(),"Choose an executable merge program.");
    QTemporaryDir folder;
    require(folder.isValid(),"Cannot create a private merge directory.");
    const auto snapshot=[&](const QString &stage,const QByteArray &bytes) {
        QFile out(folder.filePath(stage+"-"+QFileInfo(file).fileName().right(100)));
        require(out.open(QIODevice::WriteOnly|QIODevice::NewOnly) && out.write(bytes)==bytes.size() && out.flush(),
                "Cannot prepare temporary merge files.");
        if (stage!="merged") require(out.setPermissions(QFile::ReadOwner),"Cannot protect the input files.");
        return out.fileName();
    };
    QHash<QString,QString> paths;
    for (const auto &line : git.run({"ls-files","--unmerged","-z","--",file}).split('\0')) {
        if (line.isEmpty()) continue;
        const auto fields=line.left(line.indexOf('\t')).split(' ');
        require(fields.size()==3 && line.startsWith("100"),"Use whole-file resolution for links.");
        const auto side=fields[2]=="1" ? "base" : fields[2]=="2" ? "local" : "remote";
        paths[side]=snapshot(side,git.run({"cat-file","blob",QString::fromLatin1(fields[1])}));
    }
    require(paths.contains("local") && paths.contains("remote"),"Use whole-file resolution for a deleted side.");
    if (!paths.contains("base")) paths["base"]=snapshot("base",{});
    QFile original(QDir(git.root).filePath(file));
    const QFileInfo current(original);
    require(current.isFile() && current.canonicalFilePath()==current.absoluteFilePath() &&
            original.open(QIODevice::ReadOnly) && original.size()<=4*1024*1024,"Review the working file first.");
    const auto before=original.readAll();
    require(original.error()==QFile::NoError,"Could not read the working file.");
    paths["merged"]=snapshot("merged",before);
    auto args=QProcess::splitCommand(cmd.message);
    const auto pattern=QRegularExpression("\\{(base|local|remote|merged)\\}");
    QSet<QString> used;
    for (auto &arg : args) {
        QString next;
        int start=0;
        for (const auto &match : pattern.globalMatch(arg)) {
            const auto side=match.captured(1);
            next+=arg.mid(start,match.capturedStart()-start)+paths.value(side);
            start=match.capturedEnd();
            used.insert(side);
        }
        arg=next+arg.mid(start);
    }
    require(used.contains("local") && used.contains("remote") && used.contains("merged"),
            "Use {local}, {remote} and {merged} in the merge arguments.");
    invoke(git.root,cmd.extra,args,{},git.stop,128*1024,30*60*1000);
    QFile merged(paths["merged"]);
    const QFileInfo result(merged);
    require(result.isFile() && !result.isSymLink() && merged.open(QIODevice::ReadOnly) && merged.size()<=4*1024*1024,
            "The merge program did not leave a readable result.");
    const auto bytes=merged.readAll();
    require(merged.error()==QFile::NoError,"Could not read merge output.");
    require(bytes!=before,"The merge tool left the working file unchanged.");
    checkLocation(git,location);
    saveResolution(git,entry,bytes);
}
}

QByteArray copySelection(const QByteArray &patch,int hunk,const QVariantList &lines)
{
    Command cmd;
    cmd.patch=patch;
    cmd.hunk=hunk;
    cmd.selection=lines;
    // Git accepts --recount for local operations. A clipboard patch must also
    // work in clients that apply the header counts and offsets literally.
    const auto partial=selectedPatch(cmd,false);
    QByteArray output,body;
    int start=0,removed=0,added=0,delta=0;
    const auto number=[](int value){ return QByteArray::number(value); };
    const auto finish=[&] {
        if (body.isEmpty()) return;
        output+="@@ -"+number(start-(removed==0))+","+number(removed)+
                " +"+number(start+delta-(added==0))+","+number(added)+" @@\n"+body;
        delta+=added-removed;
        removed=added=0;
        body.clear();
    };
    for (const auto &line : partial.split('\n')) {
        if (line.isEmpty()) continue;
        if (line.startsWith("@@ ")) {
            finish();
            const auto range=line.split(' ').at(1).mid(1).split(',');
            start=range[0].toInt()+(range.value(1)=="0");
        } else if (!start) output+=line+'\n';
        else {
            if (line[0]==' ' || line[0]=='-') ++removed;
            if (line[0]==' ' || line[0]=='+') ++added;
            body+=line+'\n';
        }
    }
    finish();
    return output;
}

static QString trackingStart(const Runner &git,const Snapshot &state,const QString &from)
{
    const auto tracking=state.info["target"].toMap()["tracking"].toString();
    if (tracking.isEmpty()) return from;
    const auto ref="refs/remotes/"+tracking;
    git.run({"check-ref-format",ref});
    require(git.line({"rev-parse","--verify",ref})==from,"The remote branch changed. Review it again.");
    return ref;
}

QString perform(const Snapshot &state, const Command &cmd,std::stop_token stop,Progress progress)
{
    const auto &loc = state.location;
    Runner git{loc.path,stop,true,std::move(progress)};
    checkLocation(git,loc);
    const auto &verb = cmd.verb;
    require(!cmd.allRemotes || verb=="fetch" || verb=="pushTag","All remotes is only available for Fetch and Push tag.");
    if (verb=="stage" || verb=="unstage" || verb=="stageAll" || verb=="unstageAll") {
        updateIndex(git,state,cmd);
    } else if (verb=="discard" || verb=="trash" || verb=="resolve" || verb=="chooseSide") {
        require(cmd.file>=0 && cmd.file<state.entries.size(),"Select a file first.");
        const auto &entry = state.entries.at(cmd.file);
        verifyEntry(git,entry);
        require(!entry.staged,"Unstage this path first.");
        if (verb=="trash") {
            require(!entry.conflict && entry.status=="?" && cmd.value.toUtf8()==entry.path,
                    "Review the untracked file again.");
            const auto name=localName(entry.path);
            const QFileInfo info(QDir(git.root).filePath(name));
            require(info.isFile() && !info.isSymLink() && info.canonicalFilePath()==info.absoluteFilePath(),
                    "Only an untracked regular file can be moved to Trash.");
            require(git.run({"ls-files","--others","--exclude-standard","-z","--",name})==entry.path+'\0',
                    "The selected file is no longer untracked.");
            checkLocation(git,loc);
            verifyEntry(git,entry);
            require(QFile::moveToTrash(info.absoluteFilePath()),"Could not move the file to Trash.");
        } else if (verb=="resolve") saveResolution(git,entry,cmd.message.toUtf8());
        else if (verb=="chooseSide") {
            require(entry.conflict && (cmd.value=="ours" || cmd.value=="theirs"),"Select a conflict side.");
            const auto name = localName(entry.path);
            const auto stage = cmd.value=="ours" ? "2" : "3";
            bool present = false;
            const auto stages = git.run({"ls-files","-u","-z","--",name});
            require(!stages.isEmpty(),"This path is no longer conflicted.");
            for (const auto &row : stages.split('\0')) {
                if (row.isEmpty()) continue;
                require(row.startsWith("100"),"Resolve links and submodules externally.");
                if (row.left(row.indexOf('\t')).endsWith(stage)) present = true;
            }
            require(present!=cmd.option,"Review the file or deletion again.");
            checkLocation(git,loc);
            verifyEntry(git,entry);
            if (present) git.run({"checkout","--"+cmd.value,"--",name});
            else if (!entry.stamp.isEmpty()) {
                const QFileInfo file(QDir(git.root).filePath(name));
                require(file.isFile() && !file.isSymLink() && file.canonicalFilePath()==file.absoluteFilePath() &&
                        QFile::remove(file.absoluteFilePath()),"Could not remove the conflicted file.");
            }
        } else if (verb=="discard") {
            require(!entry.conflict && entry.status!="?","Discard applies only to tracked worktree changes.");
            if (cmd.hunk>=0 || !cmd.selection.isEmpty()) {
                require(!entry.staged && entry.status=="M" && !cmd.diff.filtered() &&
                        !cmd.patch.isEmpty() && cmd.patch==localDiff(git,entry,cmd.diff),
                        "Review the unfiltered worktree patch again.");
                const auto bytes=selectedPatch(cmd,true);
                checkLocation(git,loc);
                verifyEntry(git,entry);
                git.run({"apply","--reverse","--whitespace=nowarn","--recount"},bytes);
            } else git.run({"restore","--worktree","--pathspec-from-file=-","--pathspec-file-nul"},entry.path+'\0');
        }
    } else if (verb=="commit" || verb=="amend") {
        require(!cmd.message.trimmed().isEmpty(),"Enter a commit subject.");
        require(loc.operation.isEmpty(),"Finish the current operation first.");
        QStringList args{"commit","--file=-","--cleanup=whitespace"};
        if (verb=="amend") args << "--amend";
        if (cmd.option && verb=="commit") args << "--allow-empty";
        if (cmd.extra=="Sign") args << "--gpg-sign";
        if (cmd.extra=="Do not sign") args << "--no-gpg-sign";
        const auto out = git.run(args,cmd.message.toUtf8());
        return cleanMessage(QString::fromUtf8(out).section('\n',0,0));
    } else if (verb=="stashPaths") {
        require(!cmd.paths.isEmpty() && cmd.arguments.size()==cmd.paths.size() && loc.operation.isEmpty(),
                "Review the selection before saving.");
        QByteArray names;
        bool untracked=false;
        for (int i=0;i<cmd.paths.size();++i) {
            const int index=cmd.paths.at(i).toInt();
            require(index>=0 && index<state.entries.size(),"Refresh the selected paths.");
            const auto &entry=state.entries.at(index);
            require(!entry.conflict && entry.path==cmd.arguments.at(i).toUtf8() && stamp(git.root,entry.path)==entry.stamp,
                    "Selected paths changed. Review the files again.");
            untracked|=entry.status=="?";
            names+=":(top,literal)"+entry.path+'\0';
        }
        QStringList args{"--no-literal-pathspecs","stash","push","--pathspec-from-file=-","--pathspec-file-nul"};
        if (cmd.option) args<<"--keep-index";
        if (untracked) args<<"--include-untracked";
        if (!cmd.value.isEmpty()) args<<"-m"<<cmd.value;
        return cleanMessage(QString::fromUtf8(git.run(args,names)));
    } else if (verb=="clearStash") {
        const auto current=git.line({"stash","list","--format=%H","--max-count=501"}).split('\n',Qt::SkipEmptyParts);
        require(!current.isEmpty() && current==cmd.arguments && current.size()==state.stashes.size(),
                "Stash list changed or exceeds 500 entries. Refresh and review it.");
        git.run({"stash","clear"});
    } else if (verb=="stash") {
        return cleanMessage(QString::fromUtf8(git.saveStash(cmd.option,cmd.value,cmd.extra=="keep")));
    } else if (verb=="apply" || verb=="pop" || verb=="drop" || verb=="fromStash") {
        require(cmd.stash>=0 && cmd.stash<state.stashes.size(),"Choose a stash.");
        const auto ref = QString("stash@{%1}").arg(cmd.stash);
        const auto id = state.stashes.at(cmd.stash).toMap().value("id").toString();
        require(!id.isEmpty() && git.line({"rev-parse","--verify",ref})==id,
                "Stash order changed. Refresh and confirm the entry again.");
        require(cmd.extra.isEmpty() || cmd.extra==id,"The selected stash changed. Review it again.");
        if (verb=="fromStash") {
            git.run({"check-ref-format","--branch",argument(cmd.value)});
            git.run({"stash","branch",cmd.value,ref});
        } else {
            QStringList args{"stash",verb};
            if (cmd.option && verb!="drop") args << "--index";
            git.run(args << (verb=="apply" ? id : ref));
        }
    } else if (verb=="continue" || verb=="abort" || verb=="skip") {
        require(!loc.operation.isEmpty() && !(loc.operation=="merge" && verb=="skip"),"No matching operation.");
        git.run({loc.operation,"--"+verb});
    } else if (verb=="branch") {
        git.run({"check-ref-format","--branch",argument(cmd.value)});
        const auto id=argument(cmd.extra.isEmpty()?loc.head:cmd.extra);
        const auto from=trackingStart(git,state,id);
        const auto mode=from==id ? "--no-track" : "--track";
        if (cmd.options.value("switchAfter",true).toBool()) git.run({"switch","--no-overwrite-ignore",mode,"-c",cmd.value,from});
        else git.run({"branch",mode,cmd.value,from});
    } else if (verb=="switch" || verb=="detach" || verb=="merge" || verb=="rebase" ||
               verb=="cherry-pick" || verb=="revert" || verb=="hardReset") {
        return integrateChanges(git,state,cmd);
    } else if (verb=="tag") {
        QStringList args{"tag"};
        const auto mode=cmd.options.value("type").toString();
        if (mode=="Annotated" || mode=="Signed") {
            require(!cmd.message.trimmed().isEmpty(),"Enter a tag message.");
            args << (mode=="Signed" ? "--sign" : "--annotate") << "-m" << cmd.message;
        } else args << "--no-sign";
        git.run(args << argument(cmd.value) << argument(cmd.extra));
    } else if (verb=="reset") {
        require(cmd.extra=="soft" || cmd.extra=="mixed","Choose soft or mixed reset.");
        git.run({"reset","--"+cmd.extra,argument(cmd.value)});
    } else if (verb=="remote") {
        const auto push=cmd.options["push"].toString();
        static const QRegularExpression userInfo(R"(^https?://[^/]*@)",QRegularExpression::CaseInsensitiveOption);
        require(!cmd.extra.contains(userInfo) && !push.contains(userInfo),"Use Git credentials instead of embedding them in URLs.");
        if (!push.isEmpty()) argument(push);
        git.run({"remote","add",argument(cmd.value),argument(cmd.extra)});
        if (!push.isEmpty()) git.run({"remote","set-url","--push",cmd.value,push});
        if (cmd.option) {
            try { git.run({"fetch","--progress",cmd.value},{},true); }
            catch (const std::exception &e) {
                throw std::runtime_error("Remote saved. Retry Fetch only. "+std::string(e.what()));
            }
        }
    } else if (verb=="upstream") {
        git.run({"branch","--set-upstream-to="+argument(cmd.value)});
    } else if (verb=="fetch" || verb=="push" || verb=="pull" || verb=="pushTag" || verb=="pushRevision" || verb=="fetchInto") {
        return synchronize(state,cmd,git);
    } else if (verb=="submodules") {
        git.run({"submodule","update","--init","--recursive"},{},true);
    } else if (verb=="worktree") {
        const auto mode=cmd.options["mode"].toString();
        const auto path=argument(cmd.value);
        require(QFileInfo(path).isAbsolute(),"Choose an absolute path.");
        QStringList args{"worktree","add"};
        auto revision=argument(cmd.extra);
        if (mode=="Existing branch") {
            const auto name=argument(cmd.options["existing"].toString());
            const auto tip=state.info["available"].toMap().value(name).toString();
            require(!tip.isEmpty() && git.line({"rev-parse","--verify","refs/heads/"+name})==tip,
                    "Branch changed. Review it again.");
            revision=name;
        } else if (mode=="New branch") {
            const auto name=argument(cmd.options["branch"].toString());
            git.run({"check-ref-format","refs/heads/"+name});
            const auto start=trackingStart(git,state,revision);
            if (start!=revision) args<<"--track";
            revision=start;
            args<<"-b"<<name;
        } else args<<"--detach";
        git.run(args<<"--"<<path<<revision);
    } else if (verb=="identity") {
        require(!cmd.value.trimmed().isEmpty() && !cmd.extra.trimmed().isEmpty(),"Name and email are required.");
        const auto current = git.line({"config","--local","--get","user.name"},true)+'\n'+
                             git.line({"config","--local","--get","user.email"},true);
        require(current==cmd.message,"Git identity changed externally. Review it again.");
        git.run({"config","--local","user.name",cmd.value});
        git.run({"config","--local","user.email",cmd.extra});
    } else if (verb=="mergetool") {
        require(cmd.file>=0 && cmd.file<state.entries.size(),"Select a conflict first.");
        const auto &entry = state.entries.at(cmd.file);
        require(entry.conflict,"Select an unresolved file.");
        verifyEntry(git,entry);
        if (!cmd.extra.isEmpty()) {
            mergeExternal(git,loc,entry,cmd);
            return "Review the merged file before staging.";
        }
        QStringList args{"mergetool","--no-prompt"};
        if (!cmd.value.isEmpty()) args << "--tool="+argument(cmd.value);
        git.run(args << "--" << localName(entry.path));
    } else if (verb=="custom") {
        const auto bound=state.info["target"].toMap();
        const auto ref=bound["ref"].toString();
        if (!ref.isEmpty())
            require(ref.startsWith("refs/") && git.line({"rev-parse","--verify","--end-of-options",ref+"^{}"})==bound["id"].toString(),
                    "The selected reference moved. Reopen the action.");
        if (bound.contains("remote"))
            require(fetchConfig(git)==state.fetchConfig,"Remote settings changed. Review the action again.");
        if (bound.contains("file"))
            require(stamp(loc.path,bound["file"].toString().toUtf8())==state.info["fileStamp"].toByteArray(),
                    "The selected file changed. Review the action again.");
        if (cmd.option) {
            require(QProcess::startDetached(argument(cmd.value),cmd.arguments,loc.path),
                    "Cannot launch the custom action. Check the program in Settings.");
            return "Action started independently.";
        }
        return cleanMessage(QString::fromUtf8(invoke(loc.path,argument(cmd.value),cmd.arguments,{},{},128*1024,300000,true)));
    } else if (state.info.value("management")==verb && !verb.isEmpty()) {
        return manage(git,state,cmd);
    } else {
        throw std::runtime_error("Unknown operation.");
    }
    return {};
}

QString create(const QString &path, const QString &url, const QString &branch, int depth,std::stop_token stop,Progress progress)
{
    const QFileInfo target(path);
    require(!path.trimmed().isEmpty() && target.isAbsolute() && target.dir().exists(),
            "Choose an absolute destination with an existing parent.");
    require(!target.exists() || (target.isDir() && !target.isSymLink() &&
        QDir(path).isEmpty(QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot)),
        "Choose an empty directory or a new folder.");
    Runner git{target.absolutePath(),stop,true,std::move(progress)};
    if (url.isEmpty()) {
        git.run({"check-ref-format","--branch",argument(branch)});
        git.run({"init","-b",branch,"--",target.absoluteFilePath()});
    } else {
        QStringList args{"clone","--progress"};
        if (depth>0) args << "--depth" << QString::number(depth);
        if (!branch.isEmpty()) args << "--branch" << argument(branch);
        git.run(args << "--" << argument(url) << target.absoluteFilePath(),{},true);
    }
    return target.absoluteFilePath();
}
}
