module;
#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QStringList>
#include <functional>
#include <stdexcept>

module reliquary.git.queries;
import reliquary.git.command;
import reliquary.git.metadata;

namespace reliquary::git {
Checkout locate(const Target &target)
{
    const QFileInfo file(target.directory);
    const auto directory=file.isDir() ? file.canonicalFilePath() : file.canonicalPath();
    if (!file.exists() || directory.isEmpty())
        throw std::runtime_error("This folder is missing. Open another worktree or retry.");
    Reader git(directory,target.program,target.stop);
    const QStringList identity{"rev-parse","--is-bare-repository","--absolute-git-dir"};
    const QStringList common{"--path-format=absolute","--git-common-dir"};
    // Git has no NUL output for these flags. Only accept an unambiguous
    // four-line result. --show-toplevel fails on a bare repository.
    try {
        const auto fields=git.line(identity+common+QStringList{"--show-toplevel"}).split('\n');
        if (fields.size()==4 && fields[0]=="false" && QDir::isAbsolutePath(fields[1]) &&
            QDir::isAbsolutePath(fields[2]) && QDir::isAbsolutePath(fields[3]))
            return {fields[3],fields[1],fields[2],false};
    } catch (const OwnershipError &) {
        throw;
    } catch (const std::runtime_error &) {
        git.check();
    }
    const auto pair=git.line(identity);
    const auto boundary=pair.indexOf('\n');
    if (boundary<0 || (pair.first(boundary)!="true" && pair.first(boundary)!="false"))
        throw std::runtime_error("Incomplete repository identity.");
    const auto dir=pair.sliced(boundary+1);
    const bool bare=pair.first(boundary)=="true";
    const auto root=bare ? dir : git.line({"rev-parse","--show-toplevel"});
    const auto storage=git.line(QStringList{"rev-parse"}+common);
    if (!QDir::isAbsolutePath(dir) || !QDir::isAbsolutePath(root) || !QDir::isAbsolutePath(storage))
        throw std::runtime_error("Incomplete repository paths.");
    return {root,dir,storage,bare};
}

bool ownsWorktree(const Target &target)
{
    const auto dot=metadata(target.directory,".git");
    if (dot.kind==Kind::Missing) return false;
    if (dot.kind==Kind::Link) throw std::runtime_error("The .git entry must not be a symbolic link.");
    Reader git(target.directory,target.program,target.stop);
    const auto root=git.line({"rev-parse","--show-toplevel"});
    if (root.isEmpty() || QFileInfo(root).canonicalFilePath()!=QFileInfo(target.directory).canonicalFilePath())
        throw std::runtime_error("The Git working tree must be rooted at this folder.");
    return true;
}

Status status(const Target &target,StatusRequest request,const std::function<void(StatusEntry)> &visit)
{
    if (request.paths!=Paths::None && !visit) throw std::invalid_argument("Missing status entry visitor.");
    Reader git(target.directory,target.program,target.stop,Index::Worktree);
    QStringList args{"status","--porcelain=v2","-z","--no-renames","--untracked-files=all"};
    if (request.branch) args << "--branch";
    else args << "--no-ahead-behind";
    if (request.stashes) args << "--show-stash";
    if (request.inspectSubmodules) args << "--ignore-submodules=none";
    const auto data=git.read(args,16*1024*1024);
    Status result;
    QSet<QByteArrayView> deletions;
    auto invalid=[] { throw std::runtime_error("Invalid Git status entry."); };
    for (qsizetype start=0;start<data.size();) {
        git.check();
        const auto end=data.indexOf('\0',start);
        if (end<=start) invalid();
        const auto line=QByteArrayView(data).sliced(start,end-start);
        start=end+1;
        if (line.startsWith("# ")) {
            if (line.startsWith("# stash ")) {
                bool ok=false;
                result.stashes=line.sliced(8).toInt(&ok);
                if (!ok || result.stashes<0) invalid();
            } else if (line.startsWith("# branch.head ")) result.branch=QString::fromUtf8(line.sliced(14));
            else if (line.startsWith("# branch.oid ")) result.head=QString::fromLatin1(line.sliced(13));
            else if (line.startsWith("# branch.ab ")) {
                const auto counts=line.sliced(12);
                const auto sep=counts.indexOf(' ');
                if (sep<1 || sep+1>=counts.size() || counts[0]!='+' || counts[sep+1]!='-') invalid();
                bool a=false,b=false;
                result.ahead=counts.first(sep).toInt(&a);
                result.behind=counts.sliced(sep+2).toInt(&b);
                if (!a || !b || result.ahead<0 || result.behind<0) invalid();
                result.tracking=true;
            }
            continue;
        }
        const bool untracked=line.startsWith("? ");
        const bool conflict=line.startsWith("u ");
        if (!untracked && !conflict && !line.startsWith("1 ")) invalid();
        ++result.changes;
        const bool requested=request.paths==Paths::All ||
            (request.paths==Paths::New && (untracked || line.startsWith("1 A")));
        // Git emits staged deletions first, then any untracked replacements.
        // Count the path once but deliver both records to review consumers.
        const bool deleted=line.startsWith("1 D");
        if (!requested && !deleted && !(untracked && !deletions.empty())) continue;
        qsizetype offset=0;
        const int fields=untracked ? 1 : conflict ? 10 : 8;
        for (int field=0;field<fields;++field) {
            offset=line.indexOf(' ',offset)+1;
            if (!offset || offset>=line.size()) invalid();
        }
        if (!untracked && line.size()<5) invalid();
        const auto path=line.sliced(offset);
        if (deleted) deletions.insert(path);
        else if (untracked && deletions.contains(path)) --result.changes;
        if (requested) visit({line,path,untracked ? '?' : line[2],untracked ? '?' : line[3],untracked,conflict});
    }
    git.check();
    return result;
}
}
