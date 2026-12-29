module;
#include <QRegularExpression>
#include <QMimeDatabase>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <QVariant>
#include <stdexcept>
#include <stop_token>

module refspec.git;
import :process_p;

namespace refspec {
QStringList DiffOptions::arguments() const
{
    QStringList args{"--unified="+QString::number(full ? 1000000000 : std::clamp(context,1,100))};
    if (spaces) args << "--ignore-space-change" << "--ignore-blank-lines";
    if (cr) args << "--ignore-cr-at-eol";
    return args;
}

ComparisonFiles readSides(const QString &root,const Change &change,std::stop_token stop)
{
    Objects git(root,stop);
    ComparisonFiles files;
    if (change.status!="A") files.left=git.read({"cat-file","blob",change.oldId});
    if (change.status!="D") files.right=git.read({"cat-file","blob",change.id});
    return files;
}

Patch compare(const QString &path, const Change &file, std::stop_token stop,const DiffOptions &options)
{
    Objects git(path,stop);
    if (file.oldMode=="160000" || file.mode=="160000")
        return {"Submodule reference\n" + file.oldId + "\n→ " + file.id};
    if (file.id==file.oldId)
        return {file.oldMode==file.mode ? "Renamed without changes to content."
                                        : "File mode changed from "+file.oldMode+" to "+file.mode+"."};

    const bool added=file.status=="A", removed=file.status=="D";
    const auto before=added ? QString{} : file.oldId, after=removed ? QString{} : file.id;
    bool large=false;
    for (const auto &id : {before,after}) {
        if (id.isEmpty()) continue;
        bool ok = false;
        const auto size = git.line({"cat-file","-s",id}).toLongLong(&ok);
        if (!ok || size<0) throw std::runtime_error("Cannot read the revision size.");
        large|=size>1024*1024;
        if (size>diffInputBudget || ((added || removed) && large))
            return pageObjects(path,before,after,stop);
    }
    if (added || removed)
        return parsePatch(git.read({"cat-file","blob",added ? file.id : file.oldId}),added,removed,stop);

    const auto args=QStringList{"diff","--no-ext-diff","--no-textconv","--no-color",
        "--no-color-moved","--output-indicator-new=+","--output-indicator-old=-",
        "--output-indicator-context= "}+options.arguments()+QStringList{file.oldId,file.id,"--"};
    QByteArray raw;
    Patch patch;
    try { patch=readDiff(path,args,stop,raw,false); }
    catch (const LargePatch &) { return pageObjects(path,before,after,stop); }
    if (large && patch.notice.startsWith("Binary")) return pageObjects(path,before,after,stop);
    if (raw.isEmpty() && patch.media.isEmpty() && options.filtered()) return {"No differences with the current whitespace filters."};
    patch.snapshotLimited|=large;
    patch.baseRoot=path;
    patch.baseBlob=before;
    return patch;
}

Patch coloredCompare(const QString &path, const Change &file, const Preferences &prefs, std::stop_token stop)
{
    auto patch = compare(path,file,stop,prefs.diff);
    if (file.oldMode=="160000" || file.mode=="160000") {
        QVariantList sides;
        const auto folder=QDir(path).filePath(displayPath(file.after));
        const auto canonical=QDir(folder).canonicalPath();
        const bool linked=!canonical.isEmpty() && canonical==folder && QFileInfo::exists(folder+"/.git");
        QStringList changes[2];
        QString note;
        QStringList subjects{"",""};
        if (linked) {
            Objects objects(folder,stop);
            const QStringList ids{file.oldId,file.id};
            for (int i=0;i<2;++i) {
                if (ids[i].startsWith("000000000000")) continue;
                try {
                    subjects[i]=objects.line({"show","--no-patch","--no-notes","--format=%s",ids[i],"--"});
                } catch (const std::exception &) {
                    if (stop.stop_requested()) throw;
                }
            }
            if (ids.first()!=ids.last() && !ids.first().startsWith("000000000000") && !ids.last().startsWith("000000000000")) {
                try {
                    const auto list=objects.read({"log","--left-right","--no-decorate","--no-notes","--format=%m%h   %s",
                                                  "-n","201",ids.first()+"..."+ids.last(),"--"}).split('\n');
                    int shown=0;
                    for (const auto &line : list) {
                        if (line.isEmpty()) continue;
                        if (++shown>200) { note="First 200 commits. Open the submodule for more."; break; }
                        changes[line.startsWith('>')?1:0]<<QString::fromUtf8(line.mid(1));
                    }
                } catch (const std::exception &) {
                    if (stop.stop_requested()) throw;
                    note="History incomplete. Open the submodule and fetch the missing history.";
                }
            }
        } else note="Initialize the checkout from Submodules to compare local commits.";
        for (int i=0;i<2;++i) {
            const auto id=i?file.id:file.oldId;
            sides<<QVariantMap{{"id",id},{"subject",id.startsWith("000000000000")?QString("Absent"):subjects[i]},
                               {"changes",changes[i]},{"note",note}};
        }
        patch.media={{"type","gitlink"},{"sides",sides},{"path",linked?folder:QString{}}};
    } else if (patch.notice.startsWith("Binary")) {
        patch.media=mediaPreview(readSides(path,file,stop),file.status=="A",file.status=="D");
    }
    if (patch.rows.isEmpty()) return patch;
    const auto sides=prefs.colors && !patch.snapshotLimited ? readSides(path,file,stop) : ComparisonFiles{};
    decorate(patch,sides.left,sides.right,path+"/"+displayPath(file.before),path+"/"+displayPath(file.after),prefs,stop);
    return patch;
}

QVariantMap mediaPreview(const ComparisonFiles &sides,bool added,bool removed)
{
    QVariantList pair;
    bool image=false;
    for (const auto &bytes : {sides.left,sides.right}) {
        const bool absent=pair.isEmpty()?added:removed;
        const auto mime=QMimeDatabase().mimeTypeForData(bytes).name();
        QVariantMap side{{"absent",absent},{"size",bytes.size()},{"mime",mime}};
        if (!absent && QStringList{"image/png","image/jpeg","image/gif","image/webp","image/bmp"}.contains(mime)) {
            side["url"]="data:"+mime+";base64,"+QString::fromLatin1(bytes.toBase64());
            image=true;
        }
        QStringList lines;
        const auto limit=std::min<qsizetype>(bytes.size(),4096);
        for (int offset=0;offset<limit;offset+=16)
            lines<<QString("%1   %2").arg(offset,4,16,QChar('0')).arg(QString::fromLatin1(bytes.mid(offset,16).toHex(' ')));
        side["hex"]=lines;
        pair<<side;
    }
    return {{"type",image?"image":"binary"},{"sides",pair}};
}

QByteArray revisionPatch(const QString &root,const QString &base,const QString &id,const Change &change,std::stop_token stop)
{
    QStringList args{"--literal-pathspecs","diff-tree","--no-commit-id","-r","--binary","--full-index",
                     "-M100%","--no-color","--no-ext-diff","--no-textconv","--ignore-submodules=none",
                     "--submodule=short","--src-prefix=a/","--dst-prefix=b/"};
    if (base.isEmpty()) args<<"--root";
    else args<<base;
    args<<id<<"--";
    for (const auto &file : {change.before,change.after}) {
        if (file.isEmpty()) continue;
        const auto name=QString::fromUtf8(file);
        if (name.toUtf8()!=file) throw std::runtime_error("Cannot export a path that is not UTF-8.");
        if (args.last()!=name || args.last()=="--") args<<name;
    }
    const auto bytes=Objects(root,stop).read(args,16*1024*1024);
    if (bytes.isEmpty()) throw std::runtime_error("No patch available for this change.");
    return bytes;
}

Patch parsePatch(const QByteArray &data, bool added, bool removed, std::stop_token stop)
{
    // Avoid building and then discarding thousands of row maps for a
    // line-dense file. The append guard below also covers a final partial line.
    constexpr qsizetype rowBudget=16384;
    if (data.count('\n')>rowBudget+8 && !data.contains('\0'))
        return pageBytes(data,added,removed);
    Patch patch;
    int left = 1, right = 1;
    auto append = [&](char sign, const QByteArray &bytes) {
        if (stop.stop_requested()) throw std::runtime_error("Read cancelled.");
        // Keep the rich model bounded. The byte reader retains the complete
        // input instead of creating an enormous delegate or dropping rows.
        if (patch.rows.size()>=rowBudget || bytes.size()>65536) {
            patch=pageBytes(data,added,removed);
            return false;
        }
        QString oldNumber, number;
        if (sign=='-' || sign==' ') oldNumber = QString::number(left++);
        if (sign=='+' || sign==' ') number = QString::number(right++);
        if (sign=='+') ++patch.insertions;
        if (sign=='-') ++patch.deletions;
        auto text = QString::fromUtf8(bytes);
        if (text.toUtf8()!=bytes) {
            patch={.notice="This text preview requires UTF-8.",.previewLimit="Encoding"};
            return false;
        }
        if (text.endsWith('\r')) text.back() = QChar(0x240d);
        patch.rows << QVariantMap{{"left",oldNumber},{"right",number},
                                  {"sign",QString(QChar::fromLatin1(sign))},{"line",text}};
        return true;
    };
    if (added || removed) {
        const auto &bytes = data;
        if (bytes.isEmpty()) return {added ? "Empty file added." : "Empty file deleted."};
        if (bytes.contains('\0')) return {"Binary file."};
        for (int offset=0; offset<bytes.size();) {
            auto end = bytes.indexOf('\n',offset);
            if (!append(added ? '+' : '-',bytes.mid(offset,end<0 ? -1 : end-offset))) return patch;
            if (end<0) {
                append('\\',"No newline at end of file");
                break;
            }
            offset = end+1;
        }
        return patch;
    }

    static const QRegularExpression hunk(R"(^@@ -(\d+)(?:,\d+)? \+(\d+)(?:,\d+)? @@)");
    bool inHunk = false;
    // Parse in place without allocating a list for every line.
    for (qsizetype offset=0;offset<data.size();) {
        const auto end=data.indexOf('\n',offset);
        const auto line=data.mid(offset,end<0 ? -1 : end-offset);
        offset=end<0 ? data.size() : end+1;
        if (line.startsWith("@@ ")) {
            const auto match = hunk.match(QString::fromUtf8(line));
            if (!match.hasMatch()) throw std::runtime_error("Unexpected Git hunk.");
            left = match.captured(1).toInt();
            right = match.captured(2).toInt();
            inHunk = true;
            if (!append('@',line)) return patch;
        } else if (!inHunk) {
            if (line.startsWith("Binary files ")) return {"Binary files differ."};
        } else if (!line.isEmpty()) {
            if (!append(line.at(0),line.mid(line.startsWith('\\') ? 2 : 1))) return patch;
        }
    }
    if (!inHunk) return {"No text changes available."};
    return patch;
}
}
