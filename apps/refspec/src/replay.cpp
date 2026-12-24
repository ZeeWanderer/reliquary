module;
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QVariant>
#include <stdexcept>
#include <stop_token>
#include <functional>

module refspec.git;
import :command_p;

namespace refspec {
namespace {
void checkReplay(bool ok,const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

QString writePlan(const QTemporaryDir &folder,const QString &name,const QByteArray &content)
{
    QFile file(folder.filePath(name));
    checkReplay(file.open(QIODevice::WriteOnly|QIODevice::NewOnly) && file.write(content)==content.size() && file.flush(),
                "Cannot prepare the replay files.");
    return file.fileName();
}
}

QVariantMap reviewReplay(const Runner &git,const QString &verb,const QString &id)
{
    const auto location=identify(git);
    checkReplay(!location.branch.isEmpty() && location.operation.isEmpty() &&
                QRegularExpression("^(?:[0-9a-f]{40}|[0-9a-f]{64})$").match(id).hasMatch(),
                "Select a commit on the checked-out branch outside an interrupted operation.");
    checkReplay(git.run({"status","--porcelain","--untracked-files=no","--ignore-submodules=none"}).isEmpty(),
                "Commit or stash local edits before rewriting history.");
    const auto parents=git.line({"show","--no-patch","--format=%P",id,"--"});
    checkReplay(!parents.contains(' '),"Select a linear range without merges.");
    const auto range=parents.isEmpty() ? location.head : parents+".."+location.head;
    const auto lines=git.run({"log","--reverse","--max-count=501","--format=%H%x00%P%x00%s",range,"--"}).split('\n');
    QStringList ids,todo;
    auto previous=parents;
    for (const auto &line : lines) {
        if (line.isEmpty()) continue;
        const auto fields=line.split('\0');
        checkReplay(fields.size()==3 && ids.size()<500 && fields[1]==previous.toLatin1(),
                    "Select at most 500 consecutive commits without a merge.");
        previous=QString::fromLatin1(fields[0]);
        ids<<previous;
        todo<<"pick "+previous+"  "+QString::fromUtf8(fields[2]);
    }
    checkReplay(!ids.isEmpty() && ids.first()==id && ids.last()==location.head,
                "The selection must start a linear range ending at the current branch tip.");
    const auto content=verb=="reword" ? git.line({"log","-1","--format=%B",id,"--"}).trimmed() : QString{};
    return {{"management",verb},{"base",parents},{"ids",ids},{"plan",todo.join('\n')},{"message",content},
            {"text",location.branch.mid(11)+"   ·   "+QString::number(ids.size())+" commits from "+id.left(10)+
                    "\nOriginal tip   "+location.head+"\nThis rewrites local history. Use Abort if a replay stops."}};
}

QString replay(const Runner &git,const QVariantMap &review,const Command &cmd)
{
    const auto ids=review["ids"].toStringList();
    QStringList lines;
    auto pending=QSet<QString>(ids.begin(),ids.end());
    if (cmd.verb=="interactive") {
        int kept=0;
        for (const auto &line : cmd.message.split('\n',Qt::SkipEmptyParts)) {
            const auto parts=line.simplified().split(' ');
            const auto verb=parts.value(0), id=parts.value(1);
            checkReplay(QStringList{"pick","drop","edit","fixup","squash"}.contains(verb) && pending.remove(id),
                        "Use one allowed action and each original commit ID exactly once.");
            checkReplay(kept || (verb!="fixup" && verb!="squash"),"Keep a preceding commit before combining changes.");
            if (verb!="drop") ++kept;
            lines<<verb+" "+id;
        }
        checkReplay(pending.isEmpty(),"Mark removed commits with drop. Include every commit in the plan.");
        checkReplay(kept || !review["base"].toString().isEmpty(),"Keep at least one commit in the repository.");
    } else {
        checkReplay(cmd.verb!="reword" || (!cmd.message.trimmed().isEmpty() && !cmd.message.contains(QChar::Null)),
                    "Enter a new commit message.");
        checkReplay(cmd.verb!="dropCommit" || ids.size()>1 || !review["base"].toString().isEmpty(),
                    "Cannot remove the only commit.");
        for (const auto &id : ids)
            lines<<(id!=ids.first() ? "pick " : cmd.verb=="reword" ? "reword " : "drop ")+id;
    }
    QTemporaryDir folder;
    checkReplay(folder.isValid(),"Cannot create a private replay folder.");
    const auto sequence=writePlan(folder,"todo",lines.join('\n').toLatin1()+'\n');
    const auto message=cmd.verb=="reword" ? writePlan(folder,"message",cmd.message.toUtf8()+'\n') : QString{};
    QStringList args{"-c","rebase.abbreviateCommands=false","rebase","--interactive","--no-autosquash",
                     "--no-autostash","--no-update-refs","--no-rebase-merges","--no-fork-point"};
    const auto base=review["base"].toString();
    args<<(base.isEmpty() ? QString("--root") : base);
    invoke(git.root,gitProgram(),args,{},git.stop,4*1024*1024,300000,false,false,git.progress,sequence,message);
    return "Reviewed replay started at "+ids.first().left(12)+". Original tip "+ids.last();
}
}
