module;
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QVariant>
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <stop_token>
#include <stdexcept>
#include <unistd.h>

module refspec.git;
import :command_p;
import reliquary.git.command;
import reliquary.git.metadata;

namespace refspec {
namespace {
using Reader = reliquary::git::Reader;
using Index = reliquary::git::Index;
constexpr qint64 block = 4096;
constexpr qint64 reach=128*1024;

// A patch owns the source. Neither the UI nor a later request can substitute
// a different path, Git expression or command for the one reviewed here.
struct Source {
    QString root, oid;
    QByteArray path, stamp, bytes;
    qint64 size=0,headerBytes=0;
    int fd=-1;
    std::mutex cacheLock;
    qint64 cacheStart=0;
    QByteArray cached;
    ~Source() { if (fd>=0) ::close(fd); }

    void verify() const
    {
        if (!path.isEmpty() && reliquary::git::stamp(root,path)!=stamp) throw StalePreview{};
    }

    QByteArray read(qint64 start,qint64 length,std::stop_token stop)
    {
        if (stop.stop_requested()) throw std::runtime_error("Read cancelled.");
        if (!length) return {};
        if (!bytes.isEmpty()) return bytes.mid(headerBytes+start,length);
        QByteArray result;
        if (fd>=0) {
            verify();
            result.resize(length);
            qint64 done=0;
            while (done<length) {
                const auto n=::pread(fd,result.data()+done,length-done,headerBytes+start+done);
                if (n<0 && errno==EINTR) continue;
                if (n<=0) throw std::runtime_error("Cannot read this range. Refresh the file.");
                done+=n;
            }
            verify();
        } else {
            // A packed Git blob is a stream. Amortize the prefix scan over
            // adjacent scrolls. Never hold the cache lock while reading Git.
            {
                std::lock_guard lock(cacheLock);
                if (start>=cacheStart && start+length<=cacheStart+cached.size())
                    return cached.mid(start-cacheStart,length);
            }
            // Both line guards must fit, or a single long record near the
            // end of a packed object can cause a second full prefix scan.
            const auto begin=std::max<qint64>(0,start-reach);
            const auto count=std::min(size-begin,start-begin+length+reach);
            struct Complete {};
            qint64 skip=begin;
            try {
                Reader(root,gitProgram(),stop).read({"cat-file","blob",oid},0,false,[&](QByteArrayView chunk) {
                    const auto drop=std::min<qint64>(skip,chunk.size());
                    skip-=drop;
                    const auto keep=std::min<qint64>(count-result.size(),chunk.size()-drop);
                    result.append(chunk.data()+drop,keep);
                    if (result.size()==count && begin+count<size) throw Complete{};
                },{},true);
            } catch (Complete &) {}
            if (result.size()!=count) throw std::runtime_error("Incomplete Git object.");
            std::lock_guard lock(cacheLock);
            cacheStart=begin;
            cached=result;
            return result.mid(start-begin,length);
        }
        return result;
    }
};
using Input = std::shared_ptr<Source>;

Input object(const QString &root,const QString &revision,std::stop_token stop)
{
    if (revision.isEmpty()) return {};
    Reader git(root,gitProgram(),stop,Index::Worktree);
    auto result=std::make_shared<Source>();
    result->root=root;
    result->oid=revision.contains(':') ? git.line({"rev-parse","--verify","--end-of-options",revision}) : revision;
    bool ok=false;
    result->size=git.line({"cat-file","-s",result->oid}).toLongLong(&ok);
    if (!ok || result->size<0) throw std::runtime_error("Cannot read the revision size.");
    return result;
}

// Index only the navigation targets of a streamed diff, while Git's
// output is already passing through memory. Never index an entire file.
struct Changes {
    QVariantList blocks,hunks;
    qint64 headerBytes=0;
    bool lineStart=true,inHunk=false,changing=false,overflow=false;

    void append(QByteArrayView bytes,qint64 base)
    {
        if (overflow) return;
        for (qsizetype i=0;i<bytes.size();) {
            if (lineStart) {
                const auto mark=bytes[i];
                if (mark=='@') {
                    if (!inHunk) headerBytes=base+i;
                    inHunk=true;
                    hunks<<base+i-headerBytes;
                }
                const bool edit=inHunk && (mark=='+' || mark=='-');
                if (edit && !changing) blocks<<base+i-headerBytes;
                changing=edit;
                if (blocks.size()+hunks.size()>131072) {
                    overflow=true;
                    blocks.clear();
                    hunks.clear();
                    return;
                }
            }
            const auto end=bytes.indexOf('\n',i);
            lineStart=end>=0;
            if (!lineStart) break;
            i=end+1;
        }
    }
};

// Line lookup is opt-in. A seek, Home or End on a sparse file never
// triggers a prefix scan. One pass suffices even for a packed Git blob.
qint64 locateLine(Source &source,qint64 wanted,bool diff,bool old,std::stop_token stop)
{
    if (!diff && wanted==1) return 0;
    struct Found { qint64 offset; };
    qint64 pos=0,start=0;
    qint64 line=diff ? 0 : 1;
    QByteArray prefix;
    auto consume=[&](QByteArrayView chunk) {
        if (chunk.contains('\0')) throw std::runtime_error("Cannot go to a text line in binary data.");
        for (qsizetype i=0;i<chunk.size();) {
            if (stop.stop_requested()) throw std::runtime_error("Read cancelled.");
            const auto lf=chunk.indexOf('\n',i);
            const auto end=lf<0 ? chunk.size() : lf;
            if (diff && prefix.size()<96) {
                prefix.append(chunk.data()+i,std::min<qsizetype>(96-prefix.size(),end-i));
                if (line==wanted && (prefix.startsWith(' ') || prefix.startsWith(old ? '-' : '+')))
                    throw Found{start};
            }
            if (lf<0 && pos+end<source.size) break;
            if (diff) {
                if (prefix.startsWith("@@ ")) {
                    const auto plus=prefix.indexOf('+');
                    line=old ? prefix.mid(4).split(',').first().split(' ').first().toLongLong()
                             : prefix.mid(plus+1).split(',').first().split(' ').first().toLongLong();
                } else if (line && (prefix.startsWith(' ') || prefix.startsWith(old ? '-' : '+'))) {
                    ++line;
                }
                prefix.clear();
            } else if (++line==wanted && pos+end+1<source.size) throw Found{pos+end+1};
            start=pos+end+1;
            i=end+1;
        }
        pos+=chunk.size();
    };
    try {
        if (!source.oid.isEmpty()) {
            Reader(source.root,gitProgram(),stop).read({"cat-file","blob",source.oid},0,false,consume,{},true);
        } else {
            while (pos<source.size)
                consume(source.read(pos,std::min<qint64>(source.size-pos,256*1024),stop));
        }
    } catch (Found found) { return found.offset; }
    throw std::runtime_error("Line not found in this view.");
}

Patch paged(const Input &left,const Input &right,const Changes *diff=nullptr)
{
    QVariantList inputs;
    for (const auto &source : {left,right})
        if (source) inputs<<QVariantMap{{"data",QVariant::fromValue(source)},{"size",source->size}};
    const QString mode=diff ? "Unified diff" : left && right ? "File versions" : left ? "Before" : "After";
    return {.notice=mode,.media={{"type","paged"},{"mode",mode},{"inputs",inputs},{"diff",bool(diff)},
             {"changes",diff ? diff->blocks : QVariantList{}},{"hunks",diff ? diff->hunks : QVariantList{}}},.snapshotLimited=true};
}

// Like the rich view, start at the first hunk. Keep path and index
// metadata out of both the language grammar and source-line navigation.
Patch pageDiff(const Input &source,const Changes &changes)
{
    source->headerBytes=changes.headerBytes;
    source->size-=changes.headerBytes;
    return paged({},source,&changes);
}
}

Patch pageLocal(const QString &root,const QByteArray &path,const QString &base,std::stop_token stop)
{
    const auto name=QDir(root).filePath(localName(path));
    const auto meta=reliquary::git::metadata(root,path);
    if (meta.kind!=reliquary::git::Kind::Regular || QFileInfo(name).canonicalFilePath()!=name)
        throw std::runtime_error("Use whole-file actions for links, directories and submodules.");
    auto source=std::make_shared<Source>();
    source->root=root;
    source->path=path;
    source->stamp=meta.stamp;
    source->size=meta.size;
    source->fd=::open(QFile::encodeName(name).constData(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if (source->fd<0) throw std::runtime_error("Cannot open the working file.");
    source->verify();
    return paged(object(root,base,stop),source);
}

Patch pageObjects(const QString &root,const QString &before,const QString &after,std::stop_token stop)
{
    return paged(object(root,before,stop),object(root,after,stop));
}

Patch pageBytes(const QByteArray &bytes,bool added,bool removed)
{
    auto source=std::make_shared<Source>();
    source->bytes=bytes;
    source->size=bytes.size();
    if (removed || added) return paged(removed ? source : nullptr,removed ? nullptr : source);
    Changes changes;
    changes.append(bytes,0);
    return pageDiff(source,changes);
}

Patch readDiff(const QString &root,const QStringList &args,std::stop_token stop,QByteArray &raw,bool worktree)
{
    // A large generated patch has no seekable origin. Store its bytes once
    // in a private file and keep only a descriptor when the command exits.
    QTemporaryFile file;
    Changes changes;
    Reader(root,gitProgram(),stop,worktree ? Index::Worktree : Index::Isolated).read(args,0,false,[&](QByteArrayView bytes) {
        if (!file.isOpen()) {
            if (raw.size()+bytes.size()<=4*1024*1024) {
                raw.append(bytes.data(),bytes.size());
                return;
            }
            if (!file.open() || file.write(raw)!=raw.size())
                throw std::runtime_error("Cannot create temporary patch storage.");
            changes.append(raw,0);
            raw.clear();
        }
        if (file.pos()+bytes.size()>4*diffInputBudget) throw LargePatch{};
        changes.append(bytes,file.pos());
        if (file.write(bytes.data(),bytes.size())!=bytes.size())
            throw std::runtime_error("Cannot write temporary patch storage.");
    },{},true);
    if (!file.isOpen()) return parsePatch(raw,false,false,stop);
    if (!file.flush()) throw std::runtime_error("Cannot finish temporary patch storage.");
    auto source=std::make_shared<Source>();
    source->size=file.size();
    source->fd=::fcntl(file.handle(),F_DUPFD_CLOEXEC,0);
    if (source->fd<0) throw std::runtime_error("Cannot open temporary patch storage.");
    return pageDiff(source,changes);
}

PageWindow readPage(const QVariantMap &media,int side,qint64 offset,int radius,
                    qint64 line,bool old,const QString &path,const Preferences &prefs,std::stop_token stop)
{
    const auto source=media.value("inputs").toList().value(side).toMap().value("data").value<Input>();
    if (!source) throw std::runtime_error("No file selected.");
    const auto size=source->size;
    const bool diff=media.value("diff").toBool();
    if (line>0) offset=locateLine(*source,line,diff,old,stop);
    offset=std::clamp<qint64>(offset,0,size);
    const auto center=std::min(offset,std::max<qint64>(0,size-1))/block*block;
    // Normally two neighbors per side. Grow only if a wide viewport
    // would display the entire window and leave no scrollable overlap.
    radius=std::clamp(radius,2,32);
    const auto first=std::max<qint64>(center-radius*block,0);
    const auto end=std::min(size,center+(radius+1)*block);
    // Read guard bytes so a UTF-8 sequence or CRLF crossing a block seam
    // belongs to exactly one block, independently of the seek direction.
    auto begin=std::max<qint64>(0,first-1);
    auto data=source->read(begin,std::min(size,end+4)-begin,stop);
    // Align the outer edges to real line breaks. Extend only an incomplete
    // edge, with a hard bound for minified files and sparse runs without LF.
    // Keep internal blocks stable for UTF-16 cursor and overlap mapping.
    qint64 start=first,finish=end;
    if (first && data.front()!='\n' && !data.first(std::min<qsizetype>(block,data.size())).contains('\0')) {
        for (qint64 step=block;begin>0 && first-begin<reach;step*=2) {
            const auto read=std::min({step,begin,reach-(first-begin)});
            auto extra=source->read(begin-read,read,stop);
            if (extra.contains('\0')) break;
            data.prepend(extra);
            begin-=read;
            const auto lf=extra.lastIndexOf('\n');
            if (lf>=0 || !begin) { start=begin+lf+1; break; }
        }
    }
    if (end<size && data.at(end-begin-1)!='\n' && !data.last(std::min<qsizetype>(block,data.size())).contains('\0')) {
        for (qint64 step=block;finish<size && finish-end<reach;step*=2) {
            const auto read=std::min({step,size-finish,reach-(finish-end)});
            auto extra=source->read(finish,read,stop);
            if (extra.contains('\0')) { finish=end; break; }
            const auto lf=extra.indexOf('\n');
            data.truncate(finish-begin);
            data.append(extra);
            finish+=lf<0 ? read : lf+1;
            if (lf>=0) break;
        }
        if (finish<size && finish-end==reach && data.at(finish-begin-1)!='\n') finish=end;
    }
    const auto align=[&](qint64 pos) {
        auto i=pos-begin;
        if (i>0 && i<data.size() && data[i-1]=='\r' && data[i]=='\n') ++i;
        for (int n=0;n<3 && i<data.size() && (data[i]&0xc0)==0x80;++n) ++i;
        return i;
    };
    PageWindow page;
    QVariantList chunks;
    QString displayed;
    bool firstBinary=false,wasBinary=false;
    for (auto pos=start;pos<finish;pos=(pos/block+1)*block) {
        const auto from=pos ? align(pos) : qint64(0);
        const auto next=std::min((pos/block+1)*block,finish);
        const auto to=align(next);
        const auto bytes=data.sliced(from,to-from);
        const bool binary=bytes.contains('\0') || !bytes.isValidUtf8();
        if (pos==start) firstBinary=binary;
        const auto in=std::clamp<qint64>(offset-begin-from,0,bytes.size());
        QString text;
        int cursor=0;
        auto &positions=page.byteOffsets.emplaceBack();
        if (binary) {
            cursor=int(in)*3;
            for (int i=0;i<bytes.size();i+=16) {
                if (i) text+='\n';
                text+=QString::fromLatin1(bytes.mid(i,16).toHex(' '));
            }
        } else {
            text=QString::fromUtf8(bytes).replace("\r\n","\n");
            // fromUtf8 strips an initial BOM. Only the first block can
            // have a file signature. Preserve an embedded U+FEFF.
            const bool bom=bytes.startsWith("\xef\xbb\xbf");
            if (bom && pos) text.prepend(QChar(0xfeff));
            cursor=int(in);
            if (text.size()!=bytes.size()) {
                positions.reserve(text.size()+1);
                for (int i=bom && !pos ? 3 : 0;i<bytes.size();) {
                    const auto ch=static_cast<unsigned char>(bytes[i]);
                    positions.append(i);
                    if (ch>=0xf0) positions.append(i); // Both halves of a surrogate pair.
                    if (ch=='\r' && i+1<bytes.size() && bytes[i+1]=='\n') i+=2;
                    else i+=ch<0x80 ? 1 : ch<0xe0 ? 2 : ch<0xf0 ? 3 : 4;
                }
                positions.append(bytes.size());
                cursor=int(std::lower_bound(positions.cbegin(),positions.cend(),in)-positions.cbegin());
            }
        }
        if (!displayed.isEmpty() && (binary || wasBinary)) displayed+='\n';
        wasBinary=binary;
        displayed+=text;
        chunks<<QVariantMap{{"start",pos},{"end",next},{"text",text},
                            {"byteStart",begin+from},{"cursor",cursor},{"hex",binary}};
    }
    paintPage(page,displayed,diff,path,prefs,stop);
    // A long record can occupy just one edge of the window. Even with
    // adjacent short lines it needs vertical travel to reach its tail.
    const bool incomplete=(start && !firstBinary && data.at(start-begin-1)!='\n') ||
                          (finish<size && !wasBinary && data.at(finish-begin-1)!='\n');
    page.view={{"chunks",chunks},{"side",side},{"size",size},{"offset",offset},{"center",center},{"incomplete",incomplete}};
    return page;
}
}
