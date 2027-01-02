module;
#include <algorithm>
#include <QDateTime>
#include <QCryptographicHash>
#include <QDirListing>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QSaveFile>
#include <QVariant>
#include <stdexcept>
#include <stop_token>

module refspec.git;
import :process_p;
import :command_p;
import reliquary.git.queries;

namespace refspec {
namespace {
enum Origin { Head = 1, Upstream = 2, Local = 4, Remote = 8 };

int inherit(Reach &reach,const QString &id,const QStringList &parents)
{
    const int mask = reach.tips.take(id);
    if (mask) for (const auto &parent : parents) reach.tips[parent] |= mask;
    return mask;
}

QString status(int mask,bool tracked)
{
    if ((mask & Upstream) && !(mask & Head)) return "incoming";
    if (tracked && (mask & Head) && !(mask & Upstream)) return "outgoing";
    if ((mask & Remote) && !(mask & (Head | Local))) return "remote";
    return {};
}

bool objectName(const QString &s)
{
    static const QRegularExpression pattern("^(?:[0-9a-f]{40}|[0-9a-f]{64})$");
    return pattern.match(s).hasMatch();
}
}

QPair<QStringList,QString> findRepositories(const QString &path,std::stop_token stop)
{
    const auto root = QFileInfo(path).canonicalFilePath();
    if (root.isEmpty() || !QFileInfo(root).isReadable()) return {{},"Folder unavailable"};
    // Only descend into visible directories. Stop at worktree boundaries,
    // including linked worktrees, and never walk an object database.
    QStringList found, level{root};
    int remaining = 4096;
    bool limited = false;
    int skipped = 0;
    for (int depth=0;depth<=3 && !level.isEmpty();++depth) {
        QStringList next;
        for (const auto &dir : std::as_const(level)) {
            if (stop.stop_requested()) return {};
            const bool worktree = QFileInfo::exists(dir+"/.git");
            if (worktree || (QFileInfo::exists(dir+"/HEAD") && QFileInfo::exists(dir+"/objects"))) {
                try {
                    Objects(dir,stop).line({"rev-parse","--resolve-git-dir",worktree ? ".git" : "."});
                    found << dir;
                } catch (const std::exception &) { ++skipped; }
                continue;
            }
            if (depth==3 || limited) continue;
            for (const auto &child : QDirListing(dir,QDirListing::IteratorFlag::DirsOnly)) {
                if (stop.stop_requested()) return {};
                if (child.isSymLink()) continue;
                if (--remaining<=0) { limited = true; break; }
                next << child.filePath();
            }
        }
        level = std::move(next);
    }
    found.sort(Qt::CaseInsensitive);
    return {found,limited ? "Scan limit reached" : skipped ? QString("Skipped %1 invalid").arg(skipped) : QString{}};
}

ProjectLocation locate(QString directory, std::stop_token stop, bool moduleHint)
{
    const auto location=reliquary::git::locate({directory,gitProgram(),stop});
    ProjectLocation repo{location.root,location.gitDir,location.commonDir,{},location.bare};
    // A gitfile can refer to a linked worktree, an absorbed submodule or
    // an independent repository with separate storage. Never infer a parent
    // from the working directory hierarchy or parse a previous tab label.
    if (!repo.bare && (moduleHint || repo.gitDir!=repo.path+"/.git")) {
        QString owner;
        if (repo.commonDir!=repo.gitDir) {
            owner=repo.commonDir;
            if (owner.endsWith("/.git")) owner.chop(5);
        } else {
            Objects git(repo.path,stop);
            try {
                owner=git.line({"rev-parse","--show-superproject-working-tree"});
            } catch (const std::exception &) {
                // An unavailable superproject must not block opening its child.
                git.check();
            }
        }
        repo.ownerName=QFileInfo(owner).fileName();
    }
    return repo;
}

namespace {
template<typename T>
void readHead(const Objects &git,T &repo)
{
    repo.branch = git.line({"symbolic-ref","-q","HEAD"},true);
    if (repo.branch.startsWith("refs/heads/")) repo.branch.remove(0,11);
    repo.head = git.line({"rev-parse","--verify","--quiet","HEAD^{commit}"},true);
    if (!repo.head.isEmpty() && !objectName(repo.head)) throw std::runtime_error("Invalid HEAD.");
}

QString divergence(const Objects &git,const QString &head,const QString &tracking)
{
    if (tracking.isEmpty() || head.isEmpty()) return "Upstream missing";
    const auto counts = tracking==head ? QStringList{"0","0"} :
        git.line({"rev-list","--count","--left-right",head+"..."+tracking,"--"}).split('\t');
    return "↑"+counts.value(0)+"  ↓"+counts.value(1);
}
}

ProjectSummary projectSummary(const QString &directory,std::stop_token stop)
{
    const auto location=reliquary::git::locate({directory,gitProgram(),stop});
    Objects git(location.root,stop);
    ProjectSummary result;
    readHead(git,result);
    if (result.branch.isEmpty() || result.head.isEmpty()) return result;
    const auto branch="refs/heads/"+result.branch;
    const auto ref=git.line({"for-each-ref","--count=1","--format=%(refname)%00%(upstream)",branch}).split(QChar(0));
    if (ref.value(0)==branch && !ref.value(1).isEmpty()) {
        const auto tip=git.line({"rev-parse","--verify","--quiet",ref[1]+"^{commit}"},true);
        result.divergence=divergence(git,result.head,tip);
    }
    return result;
}

Repository discover(QString directory, std::stop_token stop, bool moduleHint)
{
    Repository repo;
    static_cast<ProjectLocation &>(repo)=locate(directory,stop,moduleHint);
    Objects git(repo.path,stop);
    if (!repo.bare) repo.operation = interrupted(repo.gitDir);
    readHead(git,repo);
    // The sidebar limit must never bound the immutable history snapshot.
    QSet<QString> seen;
    auto addTip = [&](const QString &id) {
        if (!id.isEmpty() && !seen.contains(id)) { seen.insert(id); repo.tips << id; }
    };
    addTip(repo.head);
    if (!repo.head.isEmpty()) repo.reach.tips[repo.head] |= Head;
    repo.remotes = git.line({"remote"}).split('\n',Qt::SkipEmptyParts);
    QString upstream, tracking;
    QHash<QString,QString> targets;
    const auto flow=repo.bare ? Flow{} : configuredFlow({repo.path,stop});
    const auto refs = git.read({"for-each-ref","--sort=refname",
        "--format=%(refname)%00%(objectname)%00%(symref)%00%(upstream)%00%(worktreepath)%00",
        "refs/heads","refs/remotes"},32*1024*1024);
    auto addRef = [&](const QString &full, const QString &id, const QByteArray &tracks={}, const QByteArray &checkout={}) {
        if (repo.refs.size()==4096) { repo.truncated = true; return; }
        QVariantMap row{{"name",full.section('/',2)},{"kind",full.section('/',1,1)},{"id",id}};
        if (tracks.startsWith("refs/remotes/")) row["trackingRef"]=QString::fromUtf8(tracks.sliced(13));
        if (full.startsWith("refs/heads/")) {
            const auto kind=flow.family(full.mid(11));
            if (!kind.isEmpty()) row["flow"]=kind;
        }
        if (!checkout.isEmpty()) row["checkout"]=QString::fromUtf8(checkout);
        repo.refs<<row;
    };
    // Worktree paths can contain newlines. Only the record terminator
    // following the last NUL separates adjacent refs.
    for (qsizetype offset=0;offset<refs.size();) {
        git.check();
        const auto end=refs.indexOf(QByteArrayView("\0\n",2),offset);
        if (end<0) throw std::runtime_error("Incomplete reference list.");
        const auto f=refs.mid(offset,end-offset).split('\0');
        offset=end+2;
        if (f.size()!=5 || !f[2].isEmpty()) continue;
        const auto id = QString::fromLatin1(f[1]);
        if (!objectName(id)) continue;
        const QString full = QString::fromUtf8(f[0]);
        addTip(id);
        repo.reach.tips[id] |= full.startsWith("refs/heads/") ? Local : Remote;
        addRef(full,id,f[3],f[4]);
        targets.insert(full,id);
        if (full=="refs/heads/"+repo.branch) upstream = QString::fromUtf8(f[3]);
    }
    // Dereference tags without asking Git to open every target for its type.
    // A packed tag may already carry the peeled identity.
    struct TagLimit {};
    QByteArray name,tip;
    auto appendTag=[&] {
        if (name.isEmpty()) return;
        addRef(QString::fromUtf8(name),QString::fromLatin1(tip));
        if (repo.truncated) throw TagLimit{};
    };
    try {
        git.read({"show-ref","--tags","--dereference"},1024*1024,true,[&](QByteArrayView line) {
            const auto space=line.indexOf(' ');
            if (space<=0) return;
            const auto ref=line.sliced(space+1);
            if (ref.endsWith("^{}") && ref.chopped(3)==name) tip=line.first(space).toByteArray();
            else {
                appendTag();
                name=ref.toByteArray();
                tip=line.first(space).toByteArray();
            }
        });
        appendTag();
    } catch (const TagLimit &) {
        // Stop the producer when the shared sidebar ceiling is reached.
    }
    tracking = targets.value(upstream);
    repo.upstream = upstream.section('/',2);
    repo.tracking = tracking;
    if (!tracking.isEmpty() && !repo.head.isEmpty()) {
        repo.reach.tracked = true;
        repo.reach.tips[tracking] |= Upstream;
    }
    if (!upstream.isEmpty()) repo.divergence=divergence(git,repo.head,tracking);
    return repo;
}

static QByteArray revisionArgs(QStringList &args, const Cursor &cursor)
{
    args << (cursor.topology ? "--topo-order" : "--date-order");
    if (cursor.firstParent) args<<"--first-parent";
    if (cursor.mode=="content")
        args << "--no-textconv" << "--no-ext-diff" << "-S"+cursor.query;
    if (cursor.mode=="author" || cursor.mode=="message")
        args << "--fixed-strings" << "--regexp-ignore-case" <<
            (cursor.mode=="author" ? "--author=" : "--grep=")+cursor.query;
    // Pass only frozen object names. Large projects can exceed ARG_MAX.
    args << "--stdin" << "--";
    if (cursor.mode=="path") args << cursor.query;
    const auto starts = cursor.tips.isEmpty() ? QStringList{cursor.start} : cursor.tips;
    return starts.join('\n').toLatin1()+'\n';
}

struct GraphRow {
    int column=0, tracks=1, pathId=-1, ink=0;
    QVariantList edges;
};

// Advance both the index and visible pages with the same state machine.
// Only visible pages materialize geometry. A pending first parent remains
// on its own path until its actual row, even if another path expects it.
static GraphRow advance(HistoryGraph &graph,const QString &id,const QStringList &parents,bool draw)
{
    auto &lanes=graph.lanes;
    const int count=lanes.size();
    GraphRow row;
    const auto columnOf=[&](const QString &target) {
        const auto i=std::find_if(lanes.cbegin(),lanes.cend(),[&](const auto &lane){return lane.next==target;});
        return int(i-lanes.cbegin());
    };
    const int column=columnOf(id);
    row.column=column;
    const auto edge=[&](int from,int to,bool upper,const HistoryLane &lane) {
        if (draw && from<graphColumns && to<graphColumns)
            row.edges<<QVariantMap{{"from",from},{"to",to},{"upper",upper},
                                   {"pathId",lane.pathId},{"ink",lane.ink}};
    };
    // Prefer a fresh ink at a join. Reuse an ending ink on this row
    // only if all visible pens were already in use.
    const auto reserved=[&] {
        unsigned mask=0;
        for (int i=0;i<qMin(lanes.size(),graphColumns);++i) {
            const int ink=lanes.at(i).ink;
            if (ink<graphColumns) mask|=1u<<ink;
        }
        return mask;
    };
    unsigned used=reserved();
    const auto takeInk=[&] {
        if (used==(1u<<graphColumns)-1) used=reserved();
        int ink=0;
        while (ink<graphColumns && (used & (1u<<ink))) ++ink;
        used|=1u<<ink;
        return ink;
    };
    // Off-screen paths first need ink when compaction makes them visible.
    for (int i=0;i<qMin(count,graphColumns);++i)
        if (lanes.at(i).ink==graphColumns) lanes[i].ink=takeInk();
    const auto open=[&](const QString &next) {
        return HistoryLane{next,graph.nextId++,lanes.size()<graphColumns ? takeInk() : graphColumns};
    };

    const auto primary=column<count ? lanes.at(column) : open(parents.value(0));
    row.pathId=primary.pathId;
    row.ink=primary.ink;
    int removed=0;
    for (int i=0;i<count;++i) {
        const int slot=i-removed;
        const auto &lane=lanes.at(slot);
        if (lane.next!=id) {
            edge(i,i,true,lane);
            edge(i,slot,false,lane);
            continue;
        }
        edge(i,column,true,lane);
        if (i==column && !parents.isEmpty()) lanes[slot].next=parents.first();
        else { lanes.removeAt(slot); ++removed; }
    }
    if (!parents.isEmpty()) {
        // Beyond the visible columns, coalesce equivalent destinations
        // so a fan of thousands of tips cannot accumulate duplicate lanes.
        if (column==count && (column<graphColumns || columnOf(primary.next)==count))
            lanes.append(primary);
        edge(column,column,false,primary);
    }
    // Additional parents fan out to the right. Reuse a path already
    // leading there without displacing unrelated first-parent paths.
    for (qsizetype i=1;i<parents.size();++i) {
        const auto &parent=parents.at(i);
        const int slot=columnOf(parent);
        if (slot==lanes.size()) lanes.append(open(parent));
        edge(column,slot,false,lanes.at(slot));
    }
    row.tracks=qMin(graphColumns,std::max({count,column+1,int(lanes.size())}));
    return row;
}

// Follow one literal path from one revision. Keep the name used at each
// commit so an indexed jump across several renames opens the right blob.
static QList<HistoryBlock> followPath(const QString &path,const Cursor &cursor,
                                     std::stop_token stop,int limit=0)
{
    Objects git(path,stop);
    QStringList args{"log","--format=%H","--no-decorate","--no-notes","--name-status","-z",
                     "--no-ext-diff","--no-textconv","--follow"};
    if (limit) args << "--max-count="+QString::number(limit);
    if (cursor.firstParent) args << "--first-parent";
    args << cursor.start << "--" << cursor.query;
    const auto parts=git.read(args,24*1024*1024).split('\0');
    QList<HistoryBlock> result;
    for (int i=0;i+2<parts.size();) {
        git.check();
        const auto id=QString::fromLatin1(parts.at(i++));
        const auto status=parts.at(i++).trimmed();
        if (!objectName(id) || status.isEmpty()) throw std::runtime_error("Invalid file history.");
        if (status.startsWith('R') || status.startsWith('C')) ++i;
        if (i>=parts.size()) throw std::runtime_error("Incomplete file history.");
        if (result.isEmpty() || result.last().paths.size()==batchSize) result.append(HistoryBlock{});
        result.last().ids+=QByteArray::fromHex(id.toLatin1());
        result.last().paths<<QString::fromUtf8(parts.at(i++));
    }
    return result;
}

QList<HistoryBlock> historyIndex(const QString &path, const Cursor &cursor, std::stop_token stop)
{
    if (cursor.mode=="follow") return followPath(path,cursor,stop);
    Objects git(path,stop);
    QStringList args=cursor.mode=="content" ?
        QStringList{"log","--no-patch","--no-decorate","--no-notes","--format=%H"} : QStringList{"rev-list"};
    if (cursor.mode.isEmpty()) args << "--parents";
    const auto input = revisionArgs(args,cursor);
    QList<HistoryBlock> blocks;
    auto reach = cursor.reach;
    HistoryGraph graph;
    int n = 0;
    qsizetype bytes = 0;
    const auto tail = git.read(args,1024*1024,false,[&](QByteArrayView record) {
        git.check();
        if (n++%batchSize==0) {
            blocks.append(HistoryBlock{{},graph});
            bytes += graph.lanes.size()*176;
        }
        const auto width = cursor.start.size();
        if (record.size()<width || (record.size()+1)%(width+1)!=0)
            throw std::runtime_error("Invalid history record.");
        const auto id = QByteArray::fromHex(record.first(width).toByteArray());
        if (id.size()*2!=width) throw std::runtime_error("Invalid revision.");
        bytes += id.size()+1;
        if (bytes>64*1024*1024) throw std::runtime_error("History index exceeds the memory budget.");
        blocks.last().ids += id;
        if (cursor.mode.isEmpty()) {
            const auto fields = QString::fromLatin1(record).split(' ');
            const auto parents = fields.mid(1,cursor.firstParent?1:-1);
            blocks.last().membership.append(char(inherit(reach,fields.first(),parents)));
            advance(graph,fields.first(),parents,false);
        }
    },input);
    if (!tail.isEmpty()) throw std::runtime_error("Incomplete history record.");
    return blocks;
}

Page history(const QString &path, Cursor cursor, std::stop_token stop, const HistoryBlock &block)
{
    if (cursor.start.isEmpty()) return {};
    if (cursor.mode=="follow" && block.ids.isEmpty()) {
        const auto found=followPath(path,cursor,stop,cursor.skip+batchSize+1);
        const int batch=cursor.skip/batchSize;
        if (found.size()<=batch) return {};
        auto page=history(path,cursor,stop,found[batch]);
        if (found.size()>batch+1) { page.next=cursor; page.next.skip+=batchSize; }
        return page;
    }
    Objects git(path,stop);
    QStringList args{"log","--no-patch","--no-decorate","--no-notes","-z",
                     "--format=%H%x00%P%x00%an%x00%at%x00%s%x00%aI%x00%cI%x00%ae"};
    QByteArray input;
    if (cursor.mode=="id") {
        static const QRegularExpression hash("^[a-fA-F0-9]{4,64}$");
        if (!hash.match(cursor.query).hasMatch()) throw std::runtime_error("Enter a hexadecimal object ID.");
        const auto wanted = git.line({"rev-parse","--verify","--quiet",cursor.query+"^{commit}"},true);
        if (wanted.isEmpty()) return {};
        QStringList walk{"rev-list"};
        const auto tips = revisionArgs(walk,cursor);
        bool found = false;
        git.read(walk,1024*1024,false,[&](QByteArrayView line) { if (line==wanted.toLatin1()) found=true; },tips);
        if (!found) return {};
        args << "--no-walk" << wanted << "--";
    } else if (block.ids.isEmpty()) {
        args << "--max-count="+QString::number(batchSize+1) << "--skip="+QString::number(cursor.skip);
        input = revisionArgs(args,cursor);
    } else {
        args << "--no-walk=unsorted";
        const auto bytes = cursor.start.size()/2;
        for (qsizetype i=0;i<block.ids.size();i+=bytes)
            args << QString::fromLatin1(block.ids.mid(i,bytes).toHex());
        args << "--";
    }
    const auto data = git.read(args,1024*1024,false,{},input);
    const auto fields = data.split('\0');
    if (fields.size()%8 != 1 || !fields.constLast().isEmpty())
        throw std::runtime_error("Malformed Git history.");
    Page page;
    auto graph = block.ids.isEmpty() ? cursor.graph : block.graph;
    for (int i=0; i+7<fields.size(); i+=8) {
        git.check();
        const auto id = QString::fromLatin1(fields.at(i));
        if (!objectName(id)) throw std::runtime_error("Invalid commit identity.");
        if (page.rows.size() == batchSize) {
            // After a merge the next object alone loses the other live branches.
            page.next = cursor;
            page.next.graph = graph;
            if (cursor.merged || !cursor.mode.isEmpty()) page.next.skip+=batchSize;
            else page.next.start = id;
            break;
        }
        const auto parents = QString::fromLatin1(fields.at(i+1)).split(' ',Qt::SkipEmptyParts);
        for (const auto &parent : parents)
            if (!objectName(parent)) throw std::runtime_error("Invalid parent identity.");
        if (parents.size()>1) cursor.merged = true;

        const auto visibleParents=cursor.firstParent ? parents.mid(0,1) : parents;
        const int mask = block.membership.isEmpty() ? inherit(cursor.reach,id,visibleParents)
                                                    : block.membership.at(page.rows.size());
        const auto node=cursor.mode.isEmpty() ? advance(graph,id,visibleParents,true) : GraphRow{};

        const auto time = QDateTime::fromSecsSinceEpoch(fields.at(i+3).toLongLong());
        auto identity=fields.at(i+7).trimmed().toLower();
        if (identity.isEmpty()) identity=fields.at(i+2);
        const auto pattern=QCryptographicHash::hash(identity,QCryptographicHash::Sha256).first(3).toHex();
        page.rows << QVariantMap{{"authorMark",QString::fromLatin1(pattern)},{"fileAtCommit",block.paths.value(page.rows.size())},{"id",id},{"status",status(mask,cursor.reach.tracked)},{"parents",parents},{"author",QString::fromUtf8(fields.at(i+2))},
            {"onHead",bool(mask & Head)},{"reachKnown",mask!=0},
            {"authorDate",QString::fromLatin1(fields.at(i+5))},{"commitDate",QString::fromLatin1(fields.at(i+6))},
            {"seconds",time.toSecsSinceEpoch()},{"date",time.toString("yyyy-MM-dd hh:mm")},{"subject",QString::fromUtf8(fields.at(i+4))},
            {"column",node.column},{"pathId",node.pathId},{"ink",node.ink},
            {"edges",node.edges},{"tracks",node.tracks}};
    }
    return page;
}

void checkTagCommits(const QString &path,const QStringList &ids,std::stop_token token)
{
    Objects git(path,token);
    for (const auto &id : ids) {
        if (!objectName(id) || git.line({"rev-parse","--quiet","--verify","--end-of-options",id+"^{commit}"},true)!=id)
            throw std::runtime_error("Select a tag that points to a local commit. Trees and blobs have no commit history.");
    }
}

QVariantMap revisionRange(const QString &path,const QString &base,const QString &target,std::stop_token token)
{
    if (!objectName(base) || !objectName(target)) throw std::runtime_error("Select two commit IDs.");
    Objects git(path,token);
    const auto range=base+"..."+target;
    const auto shared=git.line({"merge-base","--all",base,target},true).split('\n',Qt::SkipEmptyParts);
    const auto counts=git.line({"rev-list","--left-right","--count",range,"--"}).split('\t');
    const auto fields=git.read({"log","--max-count=512","--left-right","--date-order","--no-decorate",
                                "--no-notes","--no-patch","--format=%m%H%x00%s","-z",range,"--"},2*1024*1024).split('\0');
    QVariantList rows;
    for (int i=0;i+1<fields.size();i+=2) {
        const auto side=fields[i].startsWith('<') ? "Base" : "Target";
        rows << QVariantMap{{"side",side},{"id",QString::fromLatin1(fields[i].mid(1))},
                            {"subject",QString::fromUtf8(fields[i+1])}};
    }
    return {{"base",base},{"target",target},{"left",counts.value(0)},{"right",counts.value(1)},
            {"common",shared},{"rows",rows}};
}

QVariantList tree(const QString &path, const QString &id, const QString &folder, std::stop_token stop)
{
    Objects git(path,stop);
    QVariantList items;
    const auto records = git.read({"ls-tree","-z",id+":"+folder},2*1024*1024);
    for (const auto &record : records.split('\0')) {
        if (record.isEmpty()) continue;
        const auto tab = record.indexOf('\t');
        if (tab<0) throw std::runtime_error("Incomplete Git tree.");
        const auto name = record.mid(tab+1);
        const auto kind = record.left(tab).split(' ').value(1);
        const auto relative = (folder.isEmpty() ? QString{} : folder+"/")+QString::fromUtf8(name);
        items << QVariantMap{{"name",displayPath(name)},{"path",relative},{"tree",kind=="tree"},
                             {"available",kind!="commit" && name.isValidUtf8()}};
        if (items.size()>12000) throw std::runtime_error("Too many entries in this directory.");
    }
    return items;
}

namespace {
void checkSelection(const QStringList &ids)
{
    if (ids.isEmpty() || !std::all_of(ids.cbegin(),ids.cend(),objectName))
        throw std::runtime_error("Select commit revisions.");
}

void writePatch(const Objects &git,QSaveFile &out,const QStringList &args)
{
    git.read(args,1024*1024,false,[&](QByteArrayView chunk) {
        if (out.write(chunk.data(),chunk.size())!=chunk.size()) throw std::runtime_error("Failed to save the patch.");
    },{},true);
}
}

QString commitText(const QString &path,const QStringList &ids,const QString &field,std::stop_token stop)
{
    checkSelection(ids);
    const auto format=field=="message" ? "%B" : field=="author" ? "%an <%ae>" :
                      field=="committer" ? "%cn <%ce>" : field=="subject" || field=="summary" ? "%s" : "";
    if (!*format) throw std::runtime_error("Unknown commit field.");
    Objects git(path,stop);
    QStringList values;
    int remaining=16*1024*1024;
    for (qsizetype i=0;i<ids.size();i+=256) {
        const auto batch=ids.mid(i,256);
        const auto data=git.read(QStringList{"log","--no-walk=unsorted","-z","--no-notes","--no-decorate",
                                  QString("--format=%H%x00")+format}+batch+QStringList{"--"},remaining);
        remaining-=int(data.size());
        const auto fields=data.split('\0');
        if (fields.size()!=2*batch.size()+1) throw std::runtime_error("Cannot read every selected commit.");
        for (qsizetype j=0;j<batch.size();++j) {
            if (fields[2*j]!=batch[j].toLatin1()) throw std::runtime_error("Unexpected commit order.");
            auto value=QString::fromUtf8(fields[2*j+1]);
            if (value.endsWith('\n')) value.chop(1);
            if (field=="summary") value.prepend(batch[j].left(10)+" - ");
            values.append(value);
        }
    }
    return values.join(field=="message" ? "\n-----\n" : "\n");
}

void saveCommitPatches(const QString &path,const QStringList &ids,const QString &destination,std::stop_token stop)
{
    checkSelection(ids);
    Objects git(path,stop);
    QSaveFile out(destination);
    if (!out.open(QIODevice::WriteOnly)) throw std::runtime_error("Cannot open the patch destination.");
    // Exact selection, oldest first. format-patch drops merge commits and
    // reverses the input even with --no-walk. Include the first-parent diff.
    for (qsizetype end=ids.size();end>0;) {
        const auto start=qMax<qsizetype>(0,end-256);
        auto batch=ids.mid(start,end-start);
        std::reverse(batch.begin(),batch.end());
        writePatch(git,out,QStringList{"show","--no-walk=unsorted","--format=email","--no-notes","--no-decorate",
                   "--root","--stat","--patch","--binary","--full-index","--no-ext-diff","--no-textconv",
                   "--diff-merges=first-parent"}+batch+QStringList{"--"});
        end=start;
    }
    git.check();
    if (!out.commit()) throw std::runtime_error("Cannot save the patch series.");
}

void saveStashPatch(const QString &path,const QString &id,const QString &destination,std::stop_token stop)
{
    if (!QRegularExpression("^(?:[0-9a-f]{40}|[0-9a-f]{64})$").match(id).hasMatch())
        throw std::runtime_error("Select a stash to export.");
    Objects git(path,stop);
    QSaveFile out(destination);
    if (!out.open(QIODevice::WriteOnly)) throw std::runtime_error("Cannot open the patch destination.");
    writePatch(git,out,{"stash","show","-p","--binary","--include-untracked","--no-ext-diff","--no-textconv",id});
    git.check();
    if (!out.commit()) throw std::runtime_error("Cannot save the patch.");
}

void saveRevision(const QString &path,const QString &id,const QString &file,const QString &destination,
                  bool privateCopy,std::stop_token stop)
{
    static const QRegularExpression object("^(?:[0-9a-f]{40}|[0-9a-f]{64})$");
    if (!object.match(id).hasMatch() || destination.isEmpty() || file.contains(QChar::Null))
        throw std::runtime_error("Select a revision and a local destination.");
    Objects git(path,stop);
    const auto format=destination.endsWith(".tar",Qt::CaseInsensitive) ? "tar" :
                      destination.endsWith(".tar.gz",Qt::CaseInsensitive) ? "tar.gz" : "zip";
    const auto args=file.isEmpty() ? QStringList{"archive",QString("--format=")+format,id}
                                   : QStringList{"cat-file","blob",id+":"+file};
    QSaveFile out(destination);
    if (!out.open(QIODevice::WriteOnly)) throw std::runtime_error("Cannot open the destination for writing.");
    git.read(args,1024*1024,false,[&](QByteArrayView chunk) {
        if (out.write(chunk.data(),chunk.size())!=chunk.size()) throw std::runtime_error("Failed to write the selected file.");
    },{},true);
    git.check();
    if ((privateCopy && !out.setPermissions(QFile::ReadOwner)) || !out.commit())
        throw std::runtime_error("Cannot save this revision.");
}

QVariantMap priorBlame(const QString &path,const QString &id,const QString &file,int line,std::stop_token token)
{
    Objects git(path,token);
    const auto rows=git.read({"-c","core.quotePath=false","blame","--no-textconv","--porcelain","-L",
                              QString("%1,+1").arg(line),id,"--",file}).split('\n');
    const auto fields=rows.first().split(' ');
    const int original=fields.value(1).toInt();
    QString previous,oldName,newName;
    for (const auto &row : rows) {
        if (row.startsWith("previous ")) {
            const auto end=row.indexOf(' ',9);
            if (end>=0) {
                previous=QString::fromLatin1(row.sliced(9,end-9));
                oldName=QString::fromUtf8(row.mid(end+1));
            }
        } else if (row.startsWith("filename ")) newName=QString::fromUtf8(row.mid(9));
    }
    if (previous.isEmpty() || !original) throw std::runtime_error("No earlier attribution for this line.");
    if (oldName.startsWith('"') || newName.startsWith('"') || oldName.isEmpty() || newName.isEmpty())
        throw std::runtime_error("This Git-quoted path cannot be followed.");
    const auto source=QString::fromLatin1(fields.first());
    auto patch=git.read({"diff","-U0","--no-textconv","--no-ext-diff","--no-color",previous+":"+oldName,source+":"+newName});
    const QRegularExpression header(R"(^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@)");
    int mapped=original;
    for (const auto &row : patch.split('\n')) {
        if (!row.startsWith("@@ ")) continue;
        const auto h=header.match(QString::fromUtf8(row));
        if (!h.hasMatch()) continue;
        const int before=h.captured(1).toInt(),after=h.captured(3).toInt();
        const int removed=h.hasCaptured(2)?h.captured(2).toInt():1,added=h.hasCaptured(4)?h.captured(4).toInt():1;
        if (original<after) break;
        if (original<after+added) {
            mapped=before+qMin(original-after,qMax(0,removed-1));
            break;
        }
        if (added || original>after) mapped+=removed-added;
    }
    const auto content=readRevision(path,previous,oldName,true,token);
    return {{"id",previous},{"file",oldName},{"content",content},{"blame",true},
            {"line",qBound(1,mapped,qMax(1,int(content.count('\n'))))}};
}

QString readRevision(const QString &path, const QString &id, const QString &file, bool blame, std::stop_token stop)
{
    Objects git(path,stop);
    const auto bytes = blame ? git.read({"blame","--no-textconv","--date=short","--no-progress",id,"--",file})
                             : git.read({"cat-file","blob",id+":"+file});
    if (bytes.contains('\0') || !bytes.isValidUtf8()) throw std::runtime_error("Binary or non-UTF-8 file.");
    return QString::fromUtf8(bytes);
}

Details inspect(const QString &path, const QString &commit, const QString &parent, std::stop_token stop)
{
    Objects git(path,stop);
    Details result;
    result.message = git.line({"log","--no-notes","--no-decorate","-1","--format=%b",commit,"--"});
    if (parent.isEmpty()) {
        // The revision walk hides the parents of shallow boundaries. Treating
        // these as roots would misleadingly show the entire tree as added.
        const auto raw = git.read({"cat-file","commit",commit});
        const auto header = raw.left(raw.indexOf("\n\n"));
        if (header.contains("\nparent ")) {
            result.boundary = true;
            return result;
        }
    }
    QStringList args{"diff-tree","--no-commit-id","--no-abbrev","--raw","-r","-z","-M100%",
                     "--no-ext-diff","--no-textconv","--ignore-submodules=none"};
    if (parent.isEmpty()) args << "--root";
    else args << parent;
    args << commit << "--";
    const auto fields = git.read(args, 4*1024*1024).split('\0');
    for (int i=0; i<fields.size()-1;) {
        git.check();
        const auto row = fields.at(i++).mid(1).split(' ');
        if (row.size()!=5 || row[4].isEmpty() || i>=fields.size()-1)
            throw std::runtime_error("Incomplete Git file record.");
        Change change;
        change.oldMode = QString::fromLatin1(row[0]);
        change.mode = QString::fromLatin1(row[1]);
        change.oldId = QString::fromLatin1(row[2]);
        change.id = QString::fromLatin1(row[3]);
        change.status = QString::fromLatin1(row[4].left(1));
        change.before = change.after = fields.at(i++);
        if (change.status=="R" || change.status=="C") {
            if (i>=fields.size()-1) throw std::runtime_error("Missing destination path.");
            change.after = fields.at(i++);
        }
        if (!objectName(change.oldId) || !objectName(change.id))
            throw std::runtime_error("Invalid file object identity.");
        result.paths << std::move(change);
        if (result.paths.size()>20000) throw std::runtime_error("More than 20,000 changed paths in this commit.");
    }
    return result;
}

QString displayPath(const QByteArray &path)
{
    auto text = QString::fromUtf8(path);
    if (text.toUtf8()!=path) return QStringLiteral("[bytes] ") + QString::fromLatin1(path.toHex(' '));
    return text.replace("\\","\\\\").replace('\t',"\\t").replace('\n',"\\n").replace('\r',"\\r");
}
}
