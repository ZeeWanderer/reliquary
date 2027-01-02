module;
#include <QDate>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QVariant>
#include <QUrl>
#include <stdexcept>
#include <stop_token>
#include <csignal>
#include <functional>

module refspec.git;
import :command_p;
import reliquary.git;
import reliquary.git.metadata;

namespace refspec {
namespace {
// Only preview readers may turn these bounds into a displayable result.
// A command, export or external comparison still needs the complete bytes.
struct OutputLimit : std::runtime_error { using std::runtime_error::runtime_error; };
struct FileLimit : std::runtime_error {
    FileLimit() : std::runtime_error("Preview limited to files up to 1 MiB.") {}
};
}
QString cleanMessage(QString message)
{
    static const QRegularExpression params(R"((https?://[^\s?#]+)[?#][^\s]+)");
    message.replace(params,"\\1");
    static const QRegularExpression account(R"((\w+://)[^\s/@]+@)");
    static const QRegularExpression header(R"((?im)(authorization|proxy-authorization|cookie|set-cookie):[^\r\n]*)");
    static const QRegularExpression secret(R"((?i)(token|password|authorization|secret|api[_-]?key)\s*[=:]\s*\S+)");
    return message.replace(account,"\\1…@").replace(header,"\\1: …").replace(secret,"\\1=…").trimmed().left(3000);
}

QString safeOutput(const QString &text) { return cleanMessage(text); }

QByteArray invoke(const QString &root, const QString &program, QStringList args,
                  QByteArray input, std::stop_token token, int limit, int timeout,
                  bool network, bool optional,const std::function<void(const QString &)> &progress,
                  const QString &sequence,const QString &messageFile)
{
    if (token.stop_requested()) throw std::runtime_error(progress ? "Transfer stopped." : "Read cancelled.");
    auto env = reliquary::git::environment(network);
    for (auto key : {"GIT_CONFIG_PARAMETERS","GIT_CONFIG_COUNT","GIT_SHALLOW_FILE",
                     "GIT_REPLACE_REF_BASE","GIT_DIFF_OPTS","GIT_EXTERNAL_DIFF"})
        env.remove(key);
    env.insert("GIT_EDITOR","true");
    env.insert("GIT_SEQUENCE_EDITOR","true");
    // Git appends its editor filename. No text from a commit or form becomes a shell command.
    if (!sequence.isEmpty()) {
        env.insert("REFSPEC_SEQUENCE",sequence);
        env.insert("GIT_SEQUENCE_EDITOR","/bin/cp -- \"$REFSPEC_SEQUENCE\"");
    }
    if (!messageFile.isEmpty()) {
        env.insert("REFSPEC_MESSAGE",messageFile);
        env.insert("GIT_EDITOR","/bin/cp -- \"$REFSPEC_MESSAGE\"");
    }
    env.insert("GIT_MERGE_AUTOEDIT","no");
    env.insert("GIT_PAGER","cat");
    if (network) env.insert("GIT_ALLOW_PROTOCOL","ssh:https:file:git:http");
    QProcess child;
    child.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    child.setWorkingDirectory(root);
    child.setProcessEnvironment(env);
    child.start(program,args);
    if (!child.waitForStarted(4000)) throw std::runtime_error("Could not start "+program.toStdString()+".");
    if (!input.isEmpty()) child.write(input);
    child.closeWriteChannel();
    QElapsedTimer clock;
    clock.start();
    QByteArray out, err;
    auto collect = [&] {
        out += child.readAllStandardOutput();
        const auto next = child.readAllStandardError();
        err += next;
        if (progress && !next.isEmpty()) {
            // Git rewrites progress lines using carriage returns. Only relay transfer
            // counters, never arbitrary server messages, hook output or credentials.
            static const QRegularExpression counter(
                R"((Counting objects|Compressing objects|Receiving objects|Writing objects|Resolving deltas|Updating files):\s*(\d{1,3}%)\s*(\(\d+/\d+\)))");
            const auto match = counter.match(QString::fromUtf8(next.trimmed().split('\r').last()));
            if (match.hasMatch()) progress(match.captured());
        }
        if (err.size()>8192) err = err.right(8192);
    };
    while (child.state()!=QProcess::NotRunning) {
        child.waitForReadyRead(30);
        collect();
        if (token.stop_requested() || clock.elapsed()>timeout || out.size()>limit) {
            // Git and its transports run in the private session created above.
            const auto pid=child.processId();
            if (pid>1 && network && progress) {
                ::kill(-pid,SIGINT);
                if (!child.waitForFinished(1200)) ::kill(-pid,SIGKILL);
            } else child.kill();
            child.waitForFinished(1000);
            if (token.stop_requested()) throw std::runtime_error(network ?
                "Transfer stopped. Check the resulting refs before retrying." : "Read cancelled.");
            if (out.size()>limit) throw OutputLimit("Output exceeds preview limit. Check the project before retrying.");
            throw std::runtime_error("Command timed out. Check the result before retrying.");
        }
    }
    collect();
    if (out.size()>limit) throw OutputLimit("Result exceeds preview limit.");
    if (child.exitStatus()!=QProcess::NormalExit || (child.exitCode()!=0 && !(optional && child.exitCode()==1))) {
        auto reason = cleanMessage(QString::fromUtf8(err.isEmpty() ? out : err));
        if (reason.isEmpty()) reason = QString("Command failed with exit code %1").arg(child.exitCode());
        throw std::runtime_error(reason.toStdString());
    }
    // Git reports even successful worktree prune previews on stderr.
    if (args.contains("--dry-run") && args.contains("worktree") && args.contains("prune")) return out+err;
    return out;
}

QByteArray Runner::run(QStringList args, QByteArray input, bool network, bool optional, int limit) const
{
    return invoke(root,gitProgram(),QStringList{"--no-pager","-c","color.ui=false","-c","log.showSignature=false"}+args,
                  std::move(input),stop,limit,writing ? 300000 : 30000,network,optional,progress);
}

QByteArray Runner::saveStash(bool untracked,const QString &message,bool keepIndex) const
{
    // This whole-worktree command takes no paths. Git's internal clean builds
    // its own pathspec and leaves untracked files behind in literal mode.
    QStringList args{"--no-literal-pathspecs","stash","push"};
    if (keepIndex) args << "--keep-index";
    if (untracked) args << "--include-untracked";
    if (!message.isEmpty()) args << "-m" << message;
    return run(args);
}

QString Runner::line(QStringList args, bool optional) const
{
    auto value = run(std::move(args),{},false,optional,65536);
    if (value.endsWith('\n')) value.chop(1);
    return QString::fromUtf8(value);
}

QString localName(const QByteArray &bytes)
{
    auto name = QString::fromUtf8(bytes);
    if (name.toUtf8()!=bytes || name.isEmpty() || name.startsWith('/') || QDir::cleanPath(name)!=name ||
        name==".." || name.startsWith("../"))
        throw std::runtime_error("This path cannot be opened as a local UTF-8 file.");
    return name;
}

Location identify(const Runner &git)
{
    Location loc;
    loc.path = git.root;
    loc.gitDir = git.line({"rev-parse","--absolute-git-dir"});
    loc.branch = git.line({"symbolic-ref","-q","HEAD"},true);
    loc.head = git.line({"rev-parse","-q","--verify","HEAD^{commit}"},true);
    loc.operation = interrupted(loc.gitDir);
    loc.index = stamp(loc.gitDir,"index");
    return loc;
}

void checkLocation(const Runner &git, const Location &seen)
{
    if (identify(git)!=seen)
        throw std::runtime_error("The worktree, branch or index changed. Refresh and review the current state.");
}

QByteArray fetchConfig(const Runner &git)
{
    return git.run({"config","-z","--get-regexp",R"(^(remote\..*\.(fetch|push|skipfetchall|skipdefaultupdate|mirror|tagopt|prune|prunetags)|branch\..*\.(remote|merge|pushremote)|remote\.pushdefault|push\.default)$)"},{},false,true);
}

Snapshot scan(const QString &path, const QString &section, std::stop_token stop,const QVariantMap &target)
{
    Runner git{path,stop};
    Snapshot result;
    result.location = identify(git);
    if (section=="identity") {
        for (const auto &field : QStringList{"name","email"}) {
            result.info[field] = git.line({"config","--local","--get","user."+field},true);
            result.info["effective"+field] = git.line({"config","--show-origin","--get","user."+field},true);
        }
    } else if (section=="stats") {
        if (target["scan"].toBool()) {
            QStringList args{"shortlog","-sne","--no-merges"};
            const auto since=target["since"].toString().trimmed();
            const auto until=target["until"].toString().trimmed();
            if ((!since.isEmpty() && !QDate::fromString(since,Qt::ISODate).isValid()) ||
                (!until.isEmpty() && !QDate::fromString(until,Qt::ISODate).isValid()) ||
                (!until.isEmpty() && since>until))
                throw std::runtime_error("Use YYYY-MM-DD in chronological order.");
            if (!since.isEmpty()) args<<"--since-as-filter="+since+" 00:00:00";
            if (!until.isEmpty()) args<<"--until="+until+" 23:59:59";
            auto rows=git.line(args<<result.location.head<<"--").split('\n',Qt::SkipEmptyParts);
            qint64 total=0;
            for (auto &row : rows) {
                row=row.trimmed();
                total+=row.section('\t',0,0).toLongLong();
            }
            result.info["text"]=QString("%1 non-merge commits   ·   %2 contributors\n").arg(total).arg(rows.size())+
                                rows.join('\n');
        }
    } else if (section=="runAction") {
        if (target.contains("remote")) result.fetchConfig=fetchConfig(git);
        if (target.contains("file")) result.info["fileStamp"]=stamp(path,target["file"].toString().toUtf8());
    } else if (section=="worktree") {
        result.info["text"] = git.line({"worktree","list"});
        QVariantMap choices;
        const auto refs=git.run({"for-each-ref","--format=%(worktreepath)%00%(refname:lstrip=2)%00%(objectname)","refs/heads"});
        for (const auto &row : refs.split('\n')) {
            const auto fields=row.split('\0');
            if (fields.size()==3 && fields.first().isEmpty())
                choices[QString::fromUtf8(fields[1])]=QString::fromLatin1(fields[2]);
        }
        result.info["available"]=choices;
    } else if (section=="commitInfo") {
        if (!result.location.head.isEmpty()) {
            result.info["subject"]=git.line({"log","-1","--format=%B","HEAD","--"});
            result.info["author"]=git.line({"log","-1","--format=%an <%ae>","HEAD","--"});
            result.info["published"]=!git.line({"for-each-ref","--contains=HEAD","--count=1","--format=%(refname)","refs/remotes"}).isEmpty();
        }
        result.info["staged"]=git.line({"diff","--cached","--stat=72,48,12","--no-ext-diff","--"});
    } else if (section=="fetch" || section=="pull" || section=="push" || section=="pushTag" || section=="pushRevision" || section=="fetchInto" || section=="upstream" || section=="remote") {
        readNetwork(result,git,section);
    } else result.info=inspectTarget(git,section,target);
    result.info["target"]=target;
    checkLocation(git,result.location);
    return result;
}

static QStringList diffArguments(const Entry &entry,const DiffOptions &options)
{
    QStringList args{"diff","--no-ext-diff","--no-textconv","--no-renames","--no-color","--no-color-moved",
                     "--src-prefix=a/","--dst-prefix=b/","--full-index","--no-relative",
                     "--output-indicator-new=+","--output-indicator-old=-","--output-indicator-context= "};
    args << options.arguments();
    if (entry.staged) args << "--cached";
    return args << "--" << localName(entry.path);
}

QByteArray localDiff(const Runner &git, const Entry &entry,const DiffOptions &options)
{
    // Mutations require the complete patch and still fail closed on overflow.
    return git.run(diffArguments(entry,options));
}

static QByteArray readLocal(const QString &root, const QString &name)
{
    const auto path = QDir(root).filePath(name);
    QFileInfo info(path);
    if (!info.exists() && !info.isSymLink()) return {};
    if (!info.isFile() || info.isSymLink() || info.canonicalFilePath()!=path)
        throw std::runtime_error("Use whole-file actions for links, directories and submodules.");
    if (info.size()>1024*1024) throw FileLimit{};
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot read this file.");
    auto bytes=input.read(1024*1024+1);
    if (input.error()!=QFile::NoError) throw std::runtime_error("Cannot read this file.");
    if (bytes.size()>1024*1024) throw FileLimit{};
    return bytes;
}

// The file on disk says nothing about a deleted file or either side of
// a staged change. Inspect both blob headers in one process before diff.
static qint64 largestObject(const Runner &git,const QString &left,const QString &right,QString &baseBlob)
{
    QByteArray input;
    for (const auto &id : {left,right})
        if (!id.isEmpty()) input+=id.toUtf8()+'\0';
    if (input.isEmpty()) return 0;
    qint64 size=0;
    const auto rows=git.run({"cat-file","-z","--batch-check=%(objecttype) %(objectsize) %(objectname)"},input).split('\n');
    for (const auto &row : rows) {
        if (!row.startsWith("blob ")) continue;
        const auto fields=row.split(' ');
        size=std::max(size,fields.value(1).toLongLong());
        if (!left.isEmpty() && row==rows.first()) baseBlob=QString::fromLatin1(fields.value(2));
    }
    return size;
}

ComparisonFiles readSides(const Snapshot &state,int index,std::stop_token stop)
{
    Runner git{state.location.path,stop};
    const auto &entry=state.entries.at(index);
    const auto name=localName(entry.path);
    auto verify=[&] {
        checkLocation(git,state.location);
        if (!entry.staged && stamp(git.root,entry.path)!=entry.stamp)
            throw std::runtime_error("File changed. Refresh before comparing.");
    };
    verify();
    ComparisonFiles files;
    if (entry.status!="A" && entry.status!="?")
        files.left=git.run({"cat-file","blob",(entry.staged ? state.location.head : QString{})+":"+name},{},false,false,1024*1024);
    if (entry.status!="D")
        files.right=entry.staged ? git.run({"cat-file","blob",":"+name},{},false,false,1024*1024) : readLocal(git.root,name);
    verify();
    return files;
}

Preview preview(const Snapshot &snapshot, int index, const Preferences &prefs, std::stop_token stop)
{
    const auto &entry = snapshot.entries.at(index);
    Runner git{snapshot.location.path,stop};
    const auto name = localName(entry.path);
    auto verify = [&] {
        if (stamp(snapshot.location.gitDir,"index")!=snapshot.location.index ||
            (!entry.staged && stamp(git.root,entry.path)!=entry.stamp))
            throw StalePreview{};
    };
    verify();
    Preview p;
    const auto local=[&]() -> QByteArray {
        try { return readLocal(git.root,name); }
        catch (const FileLimit &) {
            p.patch=Patch::oversized();
            return {};
        }
    };
    const auto blob = [&](const QString &rev) {
        return git.run({"cat-file","blob",rev+":"+name},{},false,false,1024*1024);
    };
    if (entry.conflict) {
        const auto stages = git.run({"ls-files","-u","-z","--",name}).split('\0');
        bool binary = false;
        for (const auto &stage : stages) {
            if (stage.isEmpty()) continue;
            const auto fields = stage.left(stage.indexOf('\t')).split(' ');
            if (fields.size()!=3 || !fields[0].startsWith("100")) {
                p.patch.notice = "Resolve this link or submodule externally.";
                return p;
            }
            if (fields[2]=="2") p.oursId=QString::fromLatin1(fields[1]);
            if (fields[2]=="3") p.theirsId=QString::fromLatin1(fields[1]);
            if (fields[2]=="2") p.oursPresent = true;
            if (fields[2]=="3") p.theirsPresent = true;
            const auto id = QString::fromLatin1(fields[1]);
            if (binary || git.line({"cat-file","-s",id}).toLongLong()>1024*1024) {
                binary = true;
                continue;
            }
            const auto text = git.run({"cat-file","blob",id},{},false,false,1024*1024);
            if (text.contains('\0') || !text.isValidUtf8()) {
                binary = true;
                continue;
            }
            if (fields[2]=="1") p.base=QString::fromUtf8(text);
            if (fields[2]=="2") p.ours=QString::fromUtf8(text);
            if (fields[2]=="3") p.theirs=QString::fromUtf8(text);
        }
        p.wholeFile = true;
        if (!p.oursPresent || !p.theirsPresent) p.patch.notice = "One side deleted this file.";
        else if (binary) p.patch.notice = "Binary or large file. Choose a whole revision.";
        else {
            const auto current = local();
            if (!p.patch.previewLimit.isEmpty()) { verify(); return p; }
            const auto crlf = current.count("\r\n");
            p.crlf = crlf && current.count('\n')==crlf;
            p.editable = !current.contains('\0') && current.isValidUtf8() && (!crlf || p.crlf);
            p.result = QString::fromUtf8(current).replace("\r\n","\n");
        }
    } else {
        QByteArray before, after;
        const auto left=entry.status=="A" || entry.status=="?" ? QString{} :
                        (entry.staged ? snapshot.location.head : QString{})+":"+name;
        const auto right=entry.status=="D" ? QString{} : ":"+name;
        const auto versions=[&] {
            if (entry.staged || right.isEmpty()) return pageObjects(git.root,left,right,stop);
            return pageLocal(git.root,entry.path,left,stop);
        };
        QString baseBlob;
        auto size=entry.staged || right.isEmpty() ? 0 :
            reliquary::git::metadata(git.root,entry.path).size;
        if (size<=diffInputBudget)
            size=std::max(size,largestObject(git,left,entry.staged ? right : QString{},baseBlob));
        if (size>diffInputBudget || (size>1024*1024 && (left.isEmpty() || right.isEmpty()))) {
            p.patch=versions();
            verify();
            return p;
        }
        if (entry.status=="?") {
            after = local();
            if (!p.patch.previewLimit.isEmpty()) { verify(); return p; }
            p.patch = parsePatch(after,true,false,stop);
        } else {
            try { p.patch=readDiff(git.root,diffArguments(entry,prefs.diff),stop,p.raw,true); }
            catch (const LargePatch &) { p.patch=versions(); }
            if (!p.patch.previewLimit.isEmpty() || !p.patch.media.isEmpty()) { verify(); p.raw.clear(); return p; }
            if (p.raw.isEmpty() && prefs.diff.filtered()) p.patch.notice="No differences with the current whitespace filters.";
            p.patch.snapshotLimited=size>1024*1024;
            p.patch.baseRoot=git.root;
            p.patch.baseBlob=baseBlob;
            if (!p.patch.rows.isEmpty() && prefs.colors && !p.patch.snapshotLimited) {
                // A valid small patch can belong to a much larger file.
                // Optional syntax context must not disable partial staging.
                const auto context = [&](bool old) -> QByteArray {
                    try {
                        if (old) return blob(entry.staged ? snapshot.location.head : QString{});
                        return entry.staged ? blob("") : readLocal(git.root,name);
                    } catch (const FileLimit &) { p.patch.snapshotLimited=true; }
                      catch (const OutputLimit &) { p.patch.snapshotLimited=true; }
                      catch (const std::exception &) {
                        if (stop.stop_requested()) throw;
                    }
                    return {};
                };
                if (entry.status!="A") before = context(true);
                if (entry.status!="D") after = context(false);
            }
        }
        if (p.patch.notice.startsWith("Binary")) {
            try {
                const auto sides=entry.status=="?" ? ComparisonFiles{{},after} : readSides(snapshot,index,stop);
                p.patch.media=mediaPreview(sides,entry.status=="?" || entry.status=="A",entry.status=="D");
            } catch (const FileLimit &) { p.patch=versions(); }
              catch (const OutputLimit &) { p.patch=versions(); }
        }
        const auto path = git.root+"/"+name;
        decorate(p.patch,before,after,path,path,prefs,stop);
    }
    verify();
    return p;
}

static Details workingChanges(const Runner &git,const QString &id,const QString &path={})
{
    QStringList args{"diff","--no-ext-diff","--no-textconv","--no-renames","--name-status","-z",id,"--"};
    if (!path.isEmpty()) {
        // The selection checks the index stamp across both Git reads.
        // Even with optional locks off, diff can otherwise refresh it.
        args=QStringList{"-c","diff.autoRefreshIndex=false"}+args+QStringList{path};
    }
    const auto fields=git.run(args).split('\0');
    Details result;
    for (int i=0;i+1<fields.size();i+=2) {
        Change change;
        change.status=QString::fromLatin1(fields.at(i));
        change.before=change.after=fields.at(i+1);
        result.paths.append(change);
    }
    return result;
}

Details workingChanges(const QString &root,const QString &id,std::stop_token stop)
{
    return workingChanges(Runner{root,stop},id);
}

static Patch readWorkingPatch(const Runner &git,const QString &id,Change &change,const Preferences &prefs,
                              const QString &path,qint64 localSize)
{
    const auto &root=git.root;
    const auto stop=git.stop;
    QStringList args{"-c","diff.autoRefreshIndex=false","diff","--no-ext-diff","--no-textconv","--no-renames","--no-color","--no-relative",
                     "--src-prefix=a/","--dst-prefix=b/","--output-indicator-new=+","--output-indicator-old=-",
                     "--output-indicator-context= "};
    QByteArray raw;
    const auto base=change.status=="A" ? QString{} : id+":"+path;
    const auto versions=[&] {
        return change.status=="D" ? pageObjects(root,base,{},stop) : pageLocal(root,change.after,base,stop);
    };
    QString baseBlob;
    const auto size=std::max(localSize,largestObject(git,base,{},baseBlob));
    if (size>diffInputBudget || (size>1024*1024 && (base.isEmpty() || change.status=="D"))) return versions();
    Patch patch;
    try { patch=readDiff(root,args+prefs.diff.arguments()+QStringList{id,"--",path},stop,raw,true); }
    catch (const LargePatch &) { return versions(); }
    if (!patch.media.isEmpty()) return patch;
    // With auto-refresh disabled, name-status can report M for an identical
    // file with new timestamps. Only an unfiltered patch can clear that M.
    if (raw.isEmpty()) {
        if (!prefs.diff.filtered()) change.status="=";
        else patch.notice="No differences with the current display filters.";
        return patch;
    }
    ComparisonFiles sides;
    patch.snapshotLimited=size>1024*1024;
    patch.baseRoot=root;
    patch.baseBlob=baseBlob;
    const bool binary=patch.notice.startsWith("Binary");
    if (patch.snapshotLimited && binary) return versions();
    if (binary || (prefs.colors && !patch.rows.isEmpty() && !patch.snapshotLimited)) {
        try {
            if (!base.isEmpty()) sides.left=git.run({"cat-file","blob",base},{},false,false,1024*1024);
            if (change.status!="D") sides.right=readLocal(root,path);
            if (binary) patch.media=mediaPreview(sides,base.isEmpty(),change.status=="D");
        } catch (const std::exception &) {
            if (binary || stop.stop_requested()) throw;
        }
    }
    decorate(patch,sides.left,sides.right,path,path,prefs,stop);
    return patch;
}

Patch workingPatch(const ProjectLocation &repo,const QString &id,Change &change,const Preferences &prefs,std::stop_token stop)
{
    const auto &root=repo.path;
    const Runner git{root,stop};
    const auto path=localName(change.after);
    const auto index=stamp(repo.gitDir,"index");
    const auto local=reliquary::git::metadata(root,change.after);
    // An inspector can outlive both the original file and the index entry.
    // A replacement on disk may still be untracked after a staged deletion.
    const auto current=workingChanges(git,id,path);
    Patch patch;
    if (current.paths.isEmpty()) change.status="=";
    else {
        if (current.paths.size()!=1 || current.paths.first().after!=change.after)
            throw std::runtime_error("The working path changed. Reopen the comparison.");
        change.status=current.paths.first().status;
        patch=readWorkingPatch(git,id,change,prefs,path,change.status=="D" ? 0 : local.size);
    }
    if (change.status=="=") patch.notice="No tracked differences from this commit.";
    if (stamp(repo.gitDir,"index")!=index || stamp(root,change.after)!=local.stamp)
        throw std::runtime_error("The index or working file changed during the comparison. Select it again.");
    return patch;
}

Details stashDetails(const QString &path, const QVariantMap &stash, std::stop_token stop)
{
    const auto parents = stash.value("parents").toStringList();
    if (parents.isEmpty()) throw std::runtime_error("Missing stash base.");
    auto result = inspect(path,stash.value("id").toString(),parents.first(),stop);
    if (parents.size()>2) result.paths.append(inspect(path,parents.at(2),{},stop).paths);
    return result;
}
}
