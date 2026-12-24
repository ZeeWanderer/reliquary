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
#include <sys/stat.h>
#include <csignal>
#include <functional>

module refspec.git;
import :command_p;
import reliquary.git;

namespace refspec {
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
        env.insert("GIT_SEQUENCE_EDITOR","/usr/bin/cp -- \"$REFSPEC_SEQUENCE\"");
    }
    if (!messageFile.isEmpty()) {
        env.insert("REFSPEC_MESSAGE",messageFile);
        env.insert("GIT_EDITOR","/usr/bin/cp -- \"$REFSPEC_MESSAGE\"");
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
            if (out.size()>limit) throw std::runtime_error("Output exceeds preview limit. Check the project before retrying.");
            throw std::runtime_error("Command timed out. Check the result before retrying.");
        }
    }
    collect();
    if (out.size()>limit) throw std::runtime_error("Result exceeds preview limit.");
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

QByteArray stamp(const QString &root, const QByteArray &path)
{
    struct stat info{};
    const auto name = QFile::encodeName(root)+"/"+path;
    if (lstat(name.constData(),&info)!=0) {
        if (errno==ENOENT || errno==ENOTDIR) return {};
        throw std::runtime_error("Cannot inspect the selected path.");
    }
    QByteArray result;
    for (qint64 n : QList<qint64>{qint64(info.st_dev),qint64(info.st_ino),info.st_mode,info.st_size,
                                   info.st_ctim.tv_sec,info.st_ctim.tv_nsec,info.st_mtim.tv_sec,info.st_mtim.tv_nsec})
        result += QByteArray::number(n) + '/';
    return result;
}

QString interrupted(const QString &gitDir)
{
    QDir dir(gitDir);
    if (dir.exists("rebase-merge") || dir.exists("rebase-apply/rebasing")) return "rebase";
    if (dir.exists("rebase-apply")) return "am";
    if (dir.exists("MERGE_HEAD")) return "merge";
    if (dir.exists("CHERRY_PICK_HEAD")) return "cherry-pick";
    if (dir.exists("REVERT_HEAD")) return "revert";
    QFile todo(dir.filePath("sequencer/todo"));
    if (todo.open(QIODevice::ReadOnly)) {
        const auto step=todo.readLine(128);
        if (step.startsWith("pick ")) return "cherry-pick";
        if (step.startsWith("revert ")) return "revert";
    }
    return {};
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
    if (section=="changes" && !result.location.operation.isEmpty()) {
        QFile todo(result.location.gitDir+"/sequencer/todo");
        if (todo.open(QIODevice::ReadOnly)) {
            const auto steps=todo.read(1024*1024).trimmed().split('\n');
            if (!steps.first().isEmpty()) result.info["progress"]=QString(" · %1 remaining · ").arg(steps.size())+
                QString::fromUtf8(steps.first()).section(' ',1).left(96);
        }
    }
    if (section=="stashes") {
        const auto log = git.run({"stash","list","--max-count=500","--format=%H%x00%P%x00%gs%x00%cr","-z"});
        const auto fields = log.split('\0');
        for (int i=0;i+3<fields.size();i+=4) {
            auto parents = QString::fromLatin1(fields.at(i+1)).split(' ',Qt::SkipEmptyParts);
            result.stashes << QVariantMap{{"id",QString::fromLatin1(fields.at(i))},{"parents",parents},
                {"title",QString::fromUtf8(fields.at(i+2))},{"age",QString::fromUtf8(fields.at(i+3))}};
        }
    } else if (section=="changes") {
        const auto data = git.run({"status","--porcelain=v1","-z","--untracked-files=all","--no-renames",
                                   "--ignore-submodules=none","--no-ahead-behind"});
        for (const auto &line : data.split('\0')) {
            if (line.isEmpty()) continue;
            if (line.size()<4 || line.at(2)!=' ') throw std::runtime_error("Invalid Git status entry.");
            if (stop.stop_requested()) throw std::runtime_error("Read cancelled.");
            const auto xy = line.first(2);
            if (xy=="!!") continue;
            const bool untracked = xy=="??";
            const bool conflict = xy.contains('U') || xy=="AA" || xy=="DD";
            const bool staged = !untracked && !conflict && xy[0]!=' ';
            const bool working = untracked || conflict || xy[1]!=' ';
            const auto name = line.mid(3);
            const auto signature = stamp(path,name);
            if (working) result.entries << Entry{name,signature,conflict ? "!" : QString::fromLatin1(xy.mid(1,1)),
                                                 false,conflict,staged};
            if (staged) result.entries << Entry{name,signature,QString::fromLatin1(xy.first(1)),true,false,working};
            if (result.entries.size()>30000) throw std::runtime_error("More than 30,000 changes. Narrow the working set before reviewing.");
        }
    } else if (section=="identity") {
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

QByteArray localDiff(const Runner &git, const Entry &entry,const DiffOptions &options)
{
    QStringList args{"diff","--no-ext-diff","--no-textconv","--no-renames","--no-color","--no-color-moved",
                     "--src-prefix=a/","--dst-prefix=b/","--full-index","--no-relative",
                     "--output-indicator-new=+","--output-indicator-old=-","--output-indicator-context= "};
    args << options.arguments();
    if (entry.staged) args << "--cached";
    return git.run(args << "--" << localName(entry.path));
}

static QByteArray readLocal(const QString &root, const QString &name)
{
    const auto path = QDir(root).filePath(name);
    QFileInfo info(path);
    if (!info.exists() && !info.isSymLink()) return {};
    if (!info.isFile() || info.isSymLink() || info.canonicalFilePath()!=path)
        throw std::runtime_error("Use whole-file actions for links, directories and submodules.");
    if (info.size()>1024*1024) throw std::runtime_error("Preview limited to files up to 1 MiB.");
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot read this file.");
    return input.read(1024*1024+1);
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
            throw std::runtime_error("File or index changed. Refresh to inspect the new contents.");
    };
    verify();
    Preview p;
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
            const auto current = readLocal(git.root,name);
            const auto crlf = current.count("\r\n");
            p.crlf = crlf && current.count('\n')==crlf;
            p.editable = !current.contains('\0') && current.isValidUtf8() && (!crlf || p.crlf);
            p.result = QString::fromUtf8(current).replace("\r\n","\n");
        }
    } else {
        QByteArray before, after;
        if (entry.status=="?") {
            after = readLocal(git.root,name);
            p.patch = parsePatch(after,true,false,stop);
        } else {
            p.raw = localDiff(git,entry,prefs.diff);
            p.patch = parsePatch(p.raw,false,false,stop);
            if (p.raw.isEmpty() && prefs.diff.filtered()) p.patch.notice="No differences with the current whitespace filters.";
            if (!p.patch.rows.isEmpty() && prefs.colors) {
                // A valid small patch can belong to a much larger file.
                // Optional syntax context must not disable partial staging.
                const auto context = [&](bool old) -> QByteArray {
                    try {
                        if (old) return blob(entry.staged ? snapshot.location.head : QString{});
                        return entry.staged ? blob("") : readLocal(git.root,name);
                    } catch (const std::exception &) {
                        if (stop.stop_requested()) throw;
                        return {};
                    }
                };
                if (entry.status!="A") before = context(true);
                if (entry.status!="D") after = context(false);
            }
        }
        if (p.patch.notice.startsWith("Binary")) {
            try {
                const auto sides=entry.status=="?" ? ComparisonFiles{{},after} : readSides(snapshot,index,stop);
                p.patch.media=mediaPreview(sides,entry.status=="?" || entry.status=="A",entry.status=="D");
            } catch (const std::exception &) {
                if (stop.stop_requested()) throw;
                p.patch.notice="Binary file. Preview limited to 1 MiB per side.";
            }
        }
        const auto path = git.root+"/"+name;
        decorate(p.patch,before,after,path,path,prefs,stop);
    }
    verify();
    return p;
}

Details workingChanges(const QString &root,const QString &id,std::stop_token stop)
{
    const Runner git{root,stop};
    const auto fields=git.run({"diff","--no-ext-diff","--no-textconv","--no-renames","--name-status","-z",id,"--"}).split('\0');
    Details result;
    for (int i=0;i+1<fields.size();i+=2) {
        Change change;
        change.status=QString::fromLatin1(fields.at(i));
        change.before=change.after=fields.at(i+1);
        result.paths.append(change);
    }
    return result;
}

Patch workingPatch(const QString &root,const QString &id,const Change &change,const Preferences &prefs,std::stop_token stop)
{
    const Runner git{root,stop};
    const auto path=localName(change.after);
    QStringList args{"diff","--no-ext-diff","--no-textconv","--no-renames","--no-color","--no-relative",
                     "--src-prefix=a/","--dst-prefix=b/","--output-indicator-new=+","--output-indicator-old=-",
                     "--output-indicator-context= "};
    const auto raw=git.run(args+prefs.diff.arguments()+QStringList{id,"--",path});
    auto patch=parsePatch(raw,false,false,stop);
    if (raw.isEmpty()) patch.notice="No differences. The working file or display filters may have changed.";
    if (prefs.colors && !patch.rows.isEmpty()) {
        try {
            auto before=change.status=="A" ? QByteArray{} : git.run({"cat-file","blob",id+":"+path},{},false,false,1024*1024);
            decorate(patch,before,readLocal(root,path),path,path,prefs,stop);
        } catch (const std::exception &) {
            if (stop.stop_requested()) throw;
        }
    }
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
