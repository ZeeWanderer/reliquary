module;
#include <QDir>
#include <QDirListing>
#include <QFileInfo>
#include <QVariant>
#include <stop_token>
#include <stdexcept>

module refspec.git;
import :process_p;

namespace refspec {
namespace {
constexpr int limit = 512;

// Git also lists the primary checkout (or bare repository). Branch tips
// miss detached and prunable registrations. Reading the gitdir marker's
// size avoids touching the linked checkout, which may be on another disk.
QVariantMap worktreeCount(const QString &common,std::stop_token stop)
{
    const QFileInfo registry(common+"/worktrees");
    if (registry.isSymLink() || (registry.exists() && (!registry.isDir() || !registry.isReadable())))
        return {{"error","Unavailable worktree registrations"}};
    int count=1;
    if (registry.exists()) {
        int inspected=0;
        for (const auto &entry : QDirListing(registry.filePath(),QDirListing::IteratorFlag::IncludeHidden)) {
            if (stop.stop_requested()) return {};
            if (++inspected>2*limit) return {{"error","Too many registration entries"}};
            if (entry.isSymLink() || !entry.isDir()) continue;
            const QFileInfo marker(entry.filePath()+"/gitdir");
            if (marker.isSymLink() || !marker.isFile() || marker.size()<=0) continue;
            if (++count>limit) return {{"count",limit},{"truncated",true}};
        }
    }
    return {{"count",count}};
}

QVariantMap worktree(const QString &root, const QList<QByteArray> &fields)
{
    const auto raw = fields.first().mid(9);
    const auto location = raw.isValidUtf8() ? QString::fromUtf8(raw) : QString{};
    const auto path = QFileInfo(location).canonicalFilePath();
    const bool bare = fields.contains("bare");
    QStringList labels;
    if (path==root) labels << "Current";
    if (bare) labels << "Bare";
    for (const auto &field : fields) {
        if (field.startsWith("branch refs/heads/")) labels << QString::fromUtf8(field.mid(18));
        if (field=="detached") labels << "Detached";
        if (field.startsWith("locked")) labels << "Locked";
        if (field.startsWith("prunable")) labels << "Prunable";
    }
    const bool available = !path.isEmpty() && QFileInfo(path).isReadable() &&
        QFileInfo::exists(path+(bare ? "/HEAD" : "/.git"));
    if (!available) labels << (location.isEmpty() || QFileInfo::exists(location) ? "Unavailable" : "Missing");
    return {{"name",displayPath(raw)},{"path",available ? path : QString{}},{"detail",labels.join(" · ")},
            {"locked",labels.contains("Locked")},{"current",path==root}};
}

QVariantMap submodule(const QString &root,const QByteArray &raw,std::stop_token stop)
{
    QVariantMap row{{"name",displayPath(raw)},{"detail","Unavailable"}};
    if (raw.isEmpty() || !raw.isValidUtf8()) return row;
    const auto relative = QString::fromUtf8(raw);
    if (relative=="." || relative==".." || relative.startsWith("../") ||
        QDir::isAbsolutePath(relative) || QDir::cleanPath(relative)!=relative) return row;
    row["relative"]=relative;
    const auto path = QDir(root).filePath(relative);
    const QFileInfo dir(path);
    if (!dir.exists()) { row["detail"]="Uninitialized"; return row; }
    if (dir.canonicalFilePath()!=path || !dir.isDir() || !dir.isReadable()) return row;
    const QFileInfo marker(path+"/.git");
    if (marker.isSymLink()) return row;
    if (!marker.exists()) { row["detail"]="Uninitialized"; return row; }
    try {
        Objects(path,stop).line({"rev-parse","--resolve-git-dir",".git"});
        row["detail"]="Initialized";
        row["path"]=path;
    } catch (const std::exception &) {}
    return row;
}
}

QVariantMap navigation(const Repository &repo,const QString &section,bool expanded,std::stop_token stop)
{
    const auto &path=repo.path;
    QVariantList rows;
    if (section=="worktrees") {
        if (!expanded) return worktreeCount(repo.commonDir,stop);
        Objects git(path,stop);
        const auto data = git.read({"worktree","list","--porcelain","-z"},4*1024*1024);
        QList<QByteArray> record;
        for (const auto &field : data.split('\0')) {
            git.check();
            if (!field.isEmpty()) record << field;
            else if (!record.isEmpty()) {
                rows << worktree(path,record);
                record.clear();
                if (rows.size()>limit) break;
            }
        }
    } else {
        if (repo.bare) return {{"error","Requires a working tree"}};
        const QFileInfo config(path+"/.gitmodules");
        if (config.isSymLink() || (config.exists() && (!config.isFile() || !config.isReadable())))
            return {{"error","Unavailable .gitmodules"}};
        int count=0;
        if (config.exists()) {
            // Use Git's parser for both views, including uninitialized entries.
            // Only a deliberate expansion may inspect the configured paths.
            if (!expanded && config.size()>1024*1024) return {{"error","Large .gitmodules"}};
            Objects git(path,stop);
            const auto data = git.read({"config","--no-includes","--null","--file",".gitmodules",
                                        "--get-regexp","^submodule\\..*\\.path$"},1024*1024,true);
            for (const auto &entry : data.split('\0')) {
                git.check();
                const auto sep = entry.indexOf('\n');
                if (sep<0) continue;
                if (++count>limit) break;
                if (expanded) rows << submodule(path,entry.mid(sep+1),stop);
            }
        }
        if (!expanded) return {{"count",qMin(count,limit)},{"truncated",count>limit}};
        return {{"rows",rows},{"truncated",count>limit}};
    }
    return {{"rows",rows.mid(0,limit)},{"truncated",rows.size()>limit}};
}
}
