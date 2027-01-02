module;
#include <QCryptographicHash>
#include <QCache>
#include <QFile>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <linux/magic.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QStringTokenizer>
#include <algorithm>
#include <stdexcept>
#include <stop_token>

module reliquary.retrieval;

namespace reliquary::mcp {
namespace {
QByteArray hash(const QByteArray &value)
{
    return QCryptographicHash::hash(value,QCryptographicHash::Sha256).left(16);
}
[[noreturn]] void stale()
{
    throw std::runtime_error("The query, scope or source changed. Repeat the request without the cursor.");
}
QString normalized(const QString &value)
{
    QString result;
    result.reserve(value.size());
    for (const auto ch : value.normalized(QString::NormalizationForm_KD).toCaseFolded()) {
        if (ch.isMark()) continue;
        if (ch.isLetterOrNumber() || ch.isSurrogate()) result.append(ch);
        else if (!result.isEmpty() && !result.back().isSpace()) result.append(' ');
    }
    if (result.endsWith(' ')) result.chop(1);
    return result;
}

// Bounded typo recovery. Restrict edits to long words so short IDs and
// neighbouring volume numbers never become approximate matches.
bool closeWord(QStringView a, QStringView b)
{
    if (a.size()<4 || b.size()<4 || std::abs(a.size()-b.size())>1) return false;
    if (!std::ranges::all_of(b,[](QChar c){return c.isLetter();})) return false;
    if (a.size()>b.size()) std::swap(a,b);
    qsizetype i=0;
    while (i<a.size() && a[i]==b[i]) ++i;
    if (i==a.size()) return true;
    if (a.size()!=b.size()) return a.sliced(i)==b.sliced(i+1);
    if (a.sliced(i+1)==b.sliced(i+1)) return true;
    return i+1<a.size() && a[i]==b[i+1] && a[i+1]==b[i] && a.sliced(i+2)==b.sliced(i+2);
}
}
static thread_local std::stop_token active;
std::stop_token cancellation() { return active; }
void setCancellation(std::stop_token token) { active=token; }
void checkCancelled() { if (active.stop_requested()) throw std::runtime_error("Request cancelled."); }

bool compatibility()
{
    static const bool enabled=qEnvironmentVariableIntValue("RELIQUARY_MCP_COMPAT")==1;
    return enabled;
}

namespace {
bool local(const QByteArray &path)
{
    struct statfs fs{};
    if (::statfs(path.constData(),&fs)!=0) return false;
    switch (fs.f_type) {
    case BTRFS_SUPER_MAGIC:
    case EXT4_SUPER_MAGIC:
    case XFS_SUPER_MAGIC:
    case TMPFS_MAGIC:
        return true;
    default:
        return false;
    }
}

QByteArray stamp(const struct stat &s)
{
    // Replacing via rename changes the inode. Restoring the old mtime after
    // an in-place edit still changes ctime on the supported local filesystems.
    const quint64 words[]{quint64(s.st_dev),quint64(s.st_ino),quint64(s.st_size),
        quint64(s.st_ctim.tv_sec),quint64(s.st_ctim.tv_nsec),
        quint64(s.st_mtim.tv_sec),quint64(s.st_mtim.tv_nsec)};
    return QByteArray(reinterpret_cast<const char *>(words),sizeof(words));
}
}

QByteArray fileStamp(const QString &path)
{
    const auto bytes=QFile::encodeName(path);
    struct stat info{};
    if (!local(bytes) || ::lstat(bytes.constData(),&info)!=0 || !S_ISREG(info.st_mode)) return {};
    return stamp(info);
}

QByteArray directoryStamp(const QString &directory,const QByteArray &suffix)
{
    const auto path=QFile::encodeName(directory);
    if (!local(path)) return {};
    const int fd=::open(path.constData(),O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW|O_RDONLY);
    if (fd<0) return {};
    DIR *dir=::fdopendir(fd);
    if (!dir) { ::close(fd); return {}; }
    const auto close=qScopeGuard([dir] { ::closedir(dir); });
    struct stat initial{},entry{};
    if (::fstat(fd,&initial)!=0) return {};
    QCryptographicHash manifest(QCryptographicHash::Sha256);
    manifest.addData(stamp(initial));
    for (;;) {
        checkCancelled();
        errno=0;
        const auto *next=::readdir(dir);
        if (!next) {
            if (errno || ::fstat(fd,&entry)!=0 || stamp(entry)!=stamp(initial)) return {};
            return manifest.result();
        }
        const QByteArrayView name(next->d_name);
        if (!name.endsWith(suffix)) continue;
        if (::fstatat(fd,next->d_name,&entry,AT_SYMLINK_NOFOLLOW)!=0 || !S_ISREG(entry.st_mode)) return {};
        manifest.addData(name);
        manifest.addData(stamp(entry));
    }
}

QJsonObject cachedRead(const QString &scope,const QJsonObject &args,
                       Fingerprint fingerprint,std::function<QJsonObject()> read)
{
    if (compatibility() || qgetenv("RELIQUARY_MCP_CACHE")=="0") return read();
    const auto before=fingerprint();
    if (before.isEmpty()) return read();
    struct Item { QElapsedTimer age; QByteArray bytes; };
    static thread_local QCache<QByteArray,Item> pages(256*1024);
    const auto key=hash(QJsonDocument(QJsonArray{scope,args}).toJson(QJsonDocument::Compact)+before);
    if (auto *item=pages.object(key); item && !item->age.hasExpired(30000)) {
        return QJsonDocument::fromJson(item->bytes).object();
    }
    auto result=read();
    checkCancelled();
    if (result.contains("skipped") || before!=fingerprint()) return result;
    const auto bytes=QJsonDocument(result).toJson(QJsonDocument::Compact);
    if (bytes.size()<=65536) {
        auto *item=new Item{{},bytes};
        item->age.start();
        pages.insert(key,item,bytes.size()+256);
    }
    return result;
}

Query::Query(const QString &text) : phrase(normalized(text)),terms(phrase.split(' ',Qt::SkipEmptyParts))
{
    if (!text.trimmed().isEmpty() && terms.isEmpty()) phrase=text.trimmed().toCaseFolded();
    if (terms.size()>64) throw std::runtime_error("Use at most 64 search terms.");
}

int Query::rank(const QStringList &fields) const
{
    checkCancelled();
    if (phrase.isEmpty()) return 1;
    QStringList haystack;
    for (const auto &field:fields) {
        if (field.isEmpty()) continue;
        if (terms.isEmpty()) {
            if (field.contains(phrase,Qt::CaseInsensitive)) return 1;
            continue;
        }
        haystack.append(normalized(field));
    }
    if (haystack.isEmpty()) return 0;
    int score=0, edits=0;
    for (const auto &term:terms) {
        int best=0;
        for (qsizetype i=0;i<haystack.size();++i) {
            const auto &value=haystack[i];
            const auto at=value.indexOf(term);
            if (at<0) continue;
            const bool front=!at || value[at-1]==' ';
            const auto end=at+term.size();
            const bool whole=front && (end==value.size() || value[end]==' ');
            best=std::max(best,(whole ? 80 : front ? 60 : 45)-int(std::min<qsizetype>(i,20)));
        }
        if (!best) {
            if (++edits>1 || term.size()<4 || !std::ranges::all_of(term,[](QChar c){return c.isLetter();})) return 0;
            for (const auto &value:haystack) {
                for (const auto word:QStringTokenizer{QStringView{value},QChar(' ')})
                    if (closeWord(term,word)) {best=12; break;}
                if (best) break;
            }
            if (!best) return 0;
        }
        score+=best;
    }
    if (!edits) score+=150;
    for (qsizetype i=0;i<haystack.size();++i) {
        if (haystack[i]==phrase) return score+(i==0 ? 800 : 430);
    }
    return score+(haystack.first().contains(phrase) ? 190 : 0);
}

Page::Page(const QString &origin,const QJsonObject &arguments,const QByteArray &snapshot,const QString &field)
{
    auto values=arguments;
    cursor=values.take(field).toString();
    scope=hash(QJsonDocument(QJsonArray{2,origin,field,values}).toJson(QJsonDocument::Compact)+snapshot);
}

QString Page::after(const QString &key) const
{
    const auto data=key.toUtf8();
    return QString::fromLatin1((hash(scope+data)+data).toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals));
}

QString Page::boundary() const
{
    if (cursor.isEmpty()) return {};
    const auto raw=QByteArray::fromBase64(cursor.toLatin1(),QByteArray::Base64UrlEncoding|QByteArray::AbortOnBase64DecodingErrors);
    if (raw.size()<=16) stale();
    const auto key=QString::fromUtf8(raw.sliced(16));
    if (after(key)!=cursor) stale();
    return key;
}

int Page::position() const
{
    if (cursor.isEmpty()) return 0;
    bool ok=false;
    const int value=boundary().toInt(&ok);
    if (!ok || value<=0 || value>100000000) stale();
    return value;
}

int Page::start(const QJsonArray &rows,const QString &key) const
{
    const auto previous=boundary();
    if (previous.isEmpty()) return 0;
    for (int i=0;i<rows.size();++i)
        if (rows[i][key]==previous) return i+1;
    stale();
}

QJsonObject Page::slice(const QJsonArray &rows,const QString &key,int limit,const QString &collection,int budget) const
{
    const int begin=start(rows,key);
    QJsonArray items;
    for (int i=begin;i<rows.size() && items.size()<limit;++i) {
        const auto size=QJsonDocument(rows[i].toObject()).toJson(QJsonDocument::Compact).size();
        if (size>budget && !items.isEmpty()) break;
        budget-=int(size);
        items.append(rows[i]);
    }
    QJsonObject result{{collection,items}};
    if (begin+items.size()<rows.size())
        result.insert("cursor",after(items.at(items.size()-1)[key].toString()));
    return result;
}

QJsonObject cursorSchema()
{
    return {{"type","string"},{"minLength",1},{"maxLength",4096}};
}
}
