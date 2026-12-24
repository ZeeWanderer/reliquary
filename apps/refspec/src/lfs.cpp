module;
#include <QByteArrayList>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QVariant>
#include <algorithm>
#include <stdexcept>
#include <stop_token>
#include <functional>

module refspec.git;
import :command_p;

namespace refspec {
namespace {
void require(bool ok,const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

QByteArray digest(const QByteArray &data)
{
    return QCryptographicHash::hash(data,QCryptographicHash::Sha256);
}

// Only the digest leaves the worker. In particular, never return lfs env, which
// includes Git configuration and inherited environment variables.
QByteArray settings(const Runner &git)
{
    auto config=git.run({"config","--null","--get-regexp",R"(^(lfs\.|filter\.lfs\.|remote\.|url\.|branch\.|core\.hookspath))"},{},false,true);
    return digest(config+stamp(git.root,".lfsconfig")+git.run({"ls-files","--stage","-z","--",".lfsconfig"})+
                  git.line({"rev-parse","--verify","--quiet","HEAD"},true).toUtf8());
}

QString property(const QByteArray &env,const QByteArray &name)
{
    for (const auto &line : env.split('\n'))
        if (line.startsWith(name+'=')) return QString::fromUtf8(line.mid(name.size()+1));
    return {};
}

QString remoteAddress(const Runner &git,const QString &remote,bool push)
{
    require(!remote.isEmpty() && !remote.startsWith('-') &&
            git.line({"remote"}).split('\n').contains(remote),"Choose a configured LFS remote.");
    QStringList args{"remote","get-url"};
    if (push) args<<"--push";
    const auto url=git.line(args<<remote);
    // LFS also reads a restricted set of keys from the checkout, index or
    // HEAD. Report endpoint overrides separately from the Git transport.
    QMap<QString,QString> endpoints;
    auto load=[&](const QStringList &source,bool shared) {
        const auto entries=git.run(QStringList{"config",shared ? "--no-includes" : "--includes"}+source+
            QStringList{"-z","--get-regexp",R"(^(lfs\.(push)?url|remote\..*\.lfs(push)?url)$)"},{},false,true);
        for (const auto &line : entries.split('\0')) {
            const auto cut=line.indexOf('\n');
            if (cut<=0) continue;
            const auto key=QString::fromUtf8(line.first(cut));
            if (key=="lfs.url" || key=="remote."+remote+".lfsurl" ||
                (push && (key=="lfs.pushurl" || (!shared && key=="remote."+remote+".lfspushurl"))))
                endpoints[key]=QString::fromUtf8(line.mid(cut+1));
        }
    };
    const QFileInfo file(git.root+"/.lfsconfig");
    require(!file.isSymLink(),"Review the .lfsconfig symlink outside Refspec.");
    if (file.isFile()) load({"--file",".lfsconfig"},true);
    else {
        for (const auto &name : {":.lfsconfig","HEAD:.lfsconfig"}) {
            const auto oid=git.line({"rev-parse","--verify","--quiet",name},true);
            if (oid.isEmpty()) continue;
            load({"--blob",oid},true);
            break;
        }
    }
    load({},false);
    QString display=remote+"   ·   "+cleanMessage(url);
    for (auto it=endpoints.cbegin(); it!=endpoints.cend(); ++it)
        if (!it.value().isEmpty()) display+="\n"+it.key()+"   "+cleanMessage(it.value());
    return display;
}

QVariantList locks(const Runner &git,const QString &remote,bool mine=false)
{
    QStringList args{"lfs","locks","--remote="+remote,"--json"};
    if (mine) args<<"--verify";
    const auto doc=QJsonDocument::fromJson(git.run(args,{},true));
    require(mine ? doc.object().value("ours").isArray() : doc.isArray(),
            "Cannot read the lock list. Check Git LFS and server locking support.");
    const auto entries=mine ? doc.object().value("ours").toArray() : doc.array();
    QVariantList result;
    for (const auto &item : entries) {
        const auto row=item.toObject();
        const auto id=row["id"].toString(),path=row["path"].toString();
        require(!id.isEmpty() && !path.isEmpty(),"Incomplete lock details returned by the LFS server.");
        result<<QVariantMap{{"lockId",id},{"path",path},{"owner",row["owner"].toObject()["name"].toString()},
                            {"time",row["locked_at"].toString()},{"remote",remote}};
    }
    std::sort(result.begin(),result.end(),[](const QVariant &a,const QVariant &b){
        return a.toMap()["path"].toString()<b.toMap()["path"].toString();
    });
    return result;
}

QString transfer(const Runner &git,const QString &op,const QString &remote,QVariantMap &review)
{
    const bool push=op=="push";
    const auto tip=git.line({"rev-parse","--verify","HEAD"});
    // A fetch dry-run still issues a batch request. Push dry-runs can
    // negotiate locks. Build the review entirely from local objects and refs.
    const auto env=git.run({"lfs","env"});
    review["tip"]=tip;
    QStringList names;
    QByteArrayList objects;
    qint64 bytes=0;
    if (push) {
        // Push has no JSON preview. Only inspect sizes of the listed objects.
        const auto media=property(env,"LocalMediaDir");
        const auto output=git.run({"-c","lfs.locksverify=false","-c","lfs.url=file:///dev/null",
                                   "-c","lfs.pushurl=file:///dev/null","lfs","push","--dry-run",remote,tip});
        const QRegularExpression entry("^push ([0-9a-f]{64}) => (.*)$");
        for (const auto &line : QString::fromUtf8(output).split('\n',Qt::SkipEmptyParts)) {
            const auto match=entry.match(line);
            require(match.hasMatch() && !media.isEmpty(),"Cannot identify the objects in this LFS upload.");
            const auto oid=match.captured(1);
            const QFileInfo file(media+"/"+oid.left(2)+"/"+oid.mid(2,2)+"/"+oid);
            require(file.isFile(),"An LFS object is missing locally. Fetch it before pushing.");
            objects<<line.toUtf8();
            names<<match.captured(2);
            bytes+=file.size();
        }
    } else {
        QStringList args{"lfs","ls-files","--json"};
        const auto include=property(env,"FetchInclude"),exclude=property(env,"FetchExclude");
        if (!include.isEmpty()) args<<"--include="+include;
        if (!exclude.isEmpty()) args<<"--exclude="+exclude;
        const auto list=QJsonDocument::fromJson(git.run(args<<tip)).object().value("files");
        require(list.isArray() || list.isNull(),"Git LFS did not return a local object list. Check the installed version.");
        QSet<QString> missing;
        int pointers=0;
        for (const auto &value : list.toArray()) {
            const auto item=value.toObject();
            const auto oid=item["oid"].toString();
            require(!oid.isEmpty() && item["downloaded"].isBool(),"Cannot determine LFS cache contents.");
            objects<<QJsonDocument(item).toJson(QJsonDocument::Compact);
            const bool fill=op=="pull" && !item["checkout"].toBool();
            if (fill) ++pointers;
            if (fill || !item["downloaded"].toBool()) names<<item["name"].toString();
            if (item["downloaded"].toBool() || missing.contains(oid)) continue;
            missing.insert(oid);
            bytes+=item["size"].toInteger();
        }
        review["count"]=missing.size();
        review["pointers"]=pointers;
    }
    const auto count=push ? names.size() : review["count"].toLongLong();
    const auto behavior=push ? QString("Upload LFS objects only. No branch will be published.") :
        op=="pull" ? QString("Fill working files from cache after download. %1 pending. Skip modified files.").arg(review["pointers"].toInt()) :
                     "Download to the local object cache. Working files stay unchanged.";
    // Transfers can be enumerated by workers in different orders on recheck.
    std::sort(objects.begin(),objects.end());
    names.sort();
    review["preview"]=digest(objects.join('\0'));
    return QString("HEAD %1   ·   %2   ·   %3 bytes\n%4").arg(tip.left(10),
                   count==1 ? "1 object" : QString("%1 objects").arg(count)).arg(bytes).arg(behavior)+
           (names.isEmpty()?QString{}:"\n"+names.mid(0,10).join('\n')+(names.size()>10 ? "\n…" : ""));
}
}

QVariantMap reviewLfs(const Runner &git,const QString &verb,const QVariantMap &target)
{
    if (verb=="lfs") {
        const auto version=git.line({"lfs","version"});
        return {{"version",version.section(" (",0,0)},{"enabled",!git.line({"config","--get","filter.lfs.clean"},true).isEmpty()}};
    }
    const auto op=target["op"].toString(),remote=target["remote"].toString(),path=target["path"].toString();
    QVariantMap info{{"management",verb},{"settings",settings(git)}};
    if (verb=="lfsLocks") {
        const auto address=remoteAddress(git,remote,false);
        return {{"address",address},{"locks",locks(git,remote,target["mine"].toBool())},
                {"config",QString::fromLatin1(info["settings"].toByteArray().toHex())}};
    }
    if (target.contains("config"))
        require(target["config"].toString()==QString::fromLatin1(info["settings"].toByteArray().toHex()),
                "The remote changed. Review the lock list again.");
    QStringList args{"lfs",op};
    QString text;
    if (op=="install") {
        args<<"--local";
        text="Configure Git LFS filters and hooks for this repository. Existing custom hooks may require manual integration.";
    } else if (op=="track") {
        require(!path.trimmed().isEmpty() && !path.contains('\n') && !path.contains('\r') &&
                !path.contains(QChar::Null) && !path.startsWith('!') && !path.startsWith('#'),
                "Enter a single LFS pattern or file name.");
        require(!QFileInfo(git.root+"/.gitattributes").isSymLink(),"Review the .gitattributes symlink outside Refspec.");
        info["stamp"]=stamp(git.root,".gitattributes");
        if (target["literal"].toBool()) args<<"--filename";
        if (target["lockable"].toBool()) args<<"--lockable";
        args<<"--"<<path;
        auto preview=args;
        preview.insert(2,"--dry-run");
        const auto result=git.run(QStringList{"--no-literal-pathspecs"}+preview);
        info["preview"]=digest(result);
        text="Update .gitattributes in the working tree. Stage it separately. Existing history is unchanged.\n"+
             QString::fromUtf8(result).trimmed().left(1600);
    } else if (op=="prune") {
        const auto env=git.run({"lfs","env"});
        const auto storage=property(env,"LfsStorageDir");
        require(!storage.isEmpty() && storage==property(env,"LocalGitStorageDir")+"/lfs" &&
                !QFileInfo(storage).isSymLink() && !QFileInfo(storage+"/objects").isSymLink(),
                "Pruning shared or custom LFS storage is unavailable.");
        const auto name=property(env,"PruneRemoteName");
        text=remoteAddress(git,name,false)+"\nRemove only eligible local objects after verifying remote copies.\n";
        const auto preview=git.run({"lfs","prune","--dry-run","--no-verify-remote","--verbose"});
        auto lines=preview.trimmed().split('\n');
        std::sort(lines.begin(),lines.end());
        const auto sorted=lines.join('\n');
        info["preview"]=digest(sorted);
        text+=QString::fromUtf8(sorted).trimmed().left(1800);
        args<<"--verify-remote"<<"--verify-unreachable"<<"--when-unverified=halt";
    } else if (op=="fetch" || op=="pull" || op=="push") {
        text=remoteAddress(git,remote,op=="push")+"\n"+transfer(git,op,remote,info);
        args<<remote;
        if (op!="pull") args<<info["tip"].toString();
    } else if (op=="releaseMine") {
        text=remoteAddress(git,remote,false);
        const auto owned=locks(git,remote,true);
        require(!owned.isEmpty() && owned==target["owned"].toList(),"Your locks changed. Reload before releasing.");
        for (const auto &value : owned) text+="\n"+value.toMap()["path"].toString();
        info["owned"]=owned;
    } else if (op=="lock" || op=="unlock") {
        text=remoteAddress(git,remote,false)+"\n"+path;
        args<<"--remote="+remote;
        if (op=="lock") {
            require(path!="." && !path.split('/').contains(".git") &&
                    git.run({"ls-files","-z","--",localName(path.toUtf8())})==path.toUtf8()+'\0',
                    "Select a tracked file in this worktree.");
            args<<"--"<<path;
        } else {
            const auto id=target["lockId"].toString();
            require(!id.isEmpty(),"Select a lock from the server.");
            bool found=false;
            for (const auto &value : locks(git,remote)) {
                const auto row=value.toMap();
                if (row["lockId"]==id && row["path"]==path && row["owner"]==target["owner"] && row["time"]==target["time"])
                    found=true;
            }
            require(found,"The selected lock has changed. Reload the server locks.");
            text+="\nOwner   "+target["owner"].toString()+"   ·   Lock "+id;
            if (target["force"].toBool()) {
                args<<"--force";
                text+="\nForce release overrides the owner’s lock.";
            }
            args<<"--id="+id;
        }
    } else throw std::runtime_error("Unknown Git LFS action.");
    info["text"]=text;
    info["args"]=args;
    return info;
}

QString applyLfs(const Runner &git,const QVariantMap &review,const QVariantMap &target)
{
    require(settings(git)==review["settings"],"LFS configuration changed. Review the destination again.");
    require(reviewLfs(git,"lfsReview",target)==review,"LFS objects or attributes changed. Review again.");
    const auto args=review["args"].toStringList();
    const auto op=args.at(1);
    if (op=="releaseMine") {
        const auto rows=review["owned"].toList();
        int count=0;
        for (const auto &value : rows) {
            const auto row=value.toMap();
            try {
                require(settings(git)==review["settings"],"Lock destination changed.");
                git.run({"lfs","unlock","--remote="+row["remote"].toString(),"--id="+row["lockId"].toString()},{},true);
                ++count;
            } catch (const std::exception &e) {
                throw std::runtime_error(QString("Released %1 of %2 locks. Stopped at %3. Reload locks before retrying. %4")
                    .arg(count).arg(rows.size()).arg(row["path"].toString(),QString::fromUtf8(e.what())).toStdString());
            }
        }
        return QString("Released %1 locks.").arg(count);
    }
    // LFS builds its own Git pathspecs when materializing pointers. Literal
    // mode makes pull report success while leaving those pointers untouched.
    QStringList options{"--no-literal-pathspecs"};
    if (op=="fetch" || op=="pull") options<<"-c"<<"lfs.fetchrecentalways=false";
    const auto result=git.run(options+args,{},op!="track" && op!="install");
    return "Git LFS "+op+" completed.\n"+cleanMessage(QString::fromUtf8(result));
}
}
