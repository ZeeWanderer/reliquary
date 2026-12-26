module;
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <stdexcept>
#include <sys/stat.h>

module reliquary.git.metadata;

namespace reliquary::git {
Metadata metadata(const QString &root, const QByteArray &path)
{
    struct stat info{};
    const auto name = QFile::encodeName(root)+"/"+path;
    if (lstat(name.constData(),&info)!=0) {
        if (errno==ENOENT || errno==ENOTDIR) return {};
        throw std::runtime_error("Cannot inspect the selected path.");
    }
    QByteArray result;
#ifdef Q_OS_MACOS
    const auto changed=info.st_ctimespec, modified=info.st_mtimespec;
#else
    const auto changed=info.st_ctim, modified=info.st_mtim;
#endif
    for (qint64 n : QList<qint64>{qint64(info.st_dev),qint64(info.st_ino),info.st_mode,info.st_size,
                                   changed.tv_sec,changed.tv_nsec,modified.tv_sec,modified.tv_nsec})
        result += QByteArray::number(n) + '/';
    const auto kind = S_ISREG(info.st_mode) ? Kind::Regular : S_ISDIR(info.st_mode) ? Kind::Directory :
                      S_ISLNK(info.st_mode) ? Kind::Link : Kind::Other;
    return {kind,info.st_size,result};
}

QByteArray stamp(const QString &root, const QByteArray &path)
{
    return metadata(root,path).stamp;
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
}
