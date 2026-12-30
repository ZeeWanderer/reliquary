module;
#include <QHash>
#include <QRegularExpression>
#include <QVariant>
#include <algorithm>
#include <stdexcept>
#include <stop_token>
#include <utility>

module refspec.git;
import :process_p;

namespace refspec {
namespace {
constexpr int step=20;

int lineCount(const QByteArray &data)
{
    return int(data.count('\n'))+(!data.isEmpty() && !data.endsWith('\n'));
}

QVariantMap marker(const ContextGap &gap,int count,bool tail)
{
    QStringList directions;
    if (tail) directions<<"down";
    else if (!gap.ordinal) directions<<"up";
    else if (count<=step) directions<<"both";
    else directions<<"down"<<"up";
    return {{"id",gap.ordinal},{"count",count},{"directions",directions},{"step",step},
            {"range",gap.range},{"scope",gap.scope}};
}

void publish(QVariantMap &layout,const QVariantMap &markers)
{
    if (!markers.isEmpty()) layout["folds"]=markers;
    else layout.remove("folds");
}
}

// Only Git's unfiltered context guarantees the omitted bytes are identical.
// Work from hunk coordinates even if a replacement has different line counts.
void indexContext(Patch &patch)
{
    patch.gaps.clear();
    const auto &source=patch.source;
    if (source.options.filtered() || source.options.full || patch.rows.isEmpty() ||
        (source.left.isEmpty() && patch.baseBlob.isEmpty()) ||
        patch.rows.first().toMap().value("sign")!="@") return;
    static const QRegularExpression header(R"(^(@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@)\s*(.*)$)");
    int left=1,right=1,lastEdit=0;
    QVariantMap markers;
    auto append=[&](ContextGap gap,bool tail) {
        markers.insert(QString::number(gap.ordinal),marker(gap,gap.count,tail));
        patch.gaps.append(std::move(gap));
    };
    for (const auto &value : std::as_const(patch.rows)) {
        const auto row=value.toMap();
        const auto sign=row.value("sign").toString();
        if (sign=="+" || sign=="-") lastEdit=row.value("ordinal").toInt();
        if (sign!="@") continue;
        const auto match=header.match(row.value("line").toString());
        if (!match.hasMatch()) return;
        const auto oldStart=match.captured(2).toInt(), newStart=match.captured(4).toInt();
        const auto oldCount=match.hasCaptured(3) ? match.captured(3).toInt() : 1;
        const auto newCount=match.hasCaptured(5) ? match.captured(5).toInt() : 1;
        if (!oldCount || !newCount || oldStart-left!=newStart-right || oldStart<left) return;
        if (oldStart>left)
            append({row.value("ordinal").toInt(),row.value("pair").toInt(),left,right,oldStart-left,
                    match.captured(1),match.captured(6)},false);
        left=oldStart+oldCount;
        right=newStart+newCount;
    }
    // With syntax disabled or a large blob, avoid reading the entire object
    // merely to count its suffix. A short final context already proves EOF.
    const int remaining=source.left.isEmpty() ? -1 : lineCount(source.left)-left+1;
    if (remaining>0 || (remaining<0 && patch.rows.size()-lastEdit-1>=source.options.context &&
                        patch.rows.last().toMap().value("sign")==" "))
        append({int(patch.rows.size()),int(patch.split.size()),left,right,remaining},true);
    // Leave the bracket its own lane even beside six-digit line numbers.
    const int digits=QString::number(std::max(left,right)-1+std::max(0,remaining)).size();
    if (!markers.isEmpty() && digits>3) {
        patch.unifiedLayout["numberInset"]=8*(digits-3);
        patch.splitLayout["numberInset"]=8*(digits-3);
    }
    publish(patch.unifiedLayout,markers);
    publish(patch.splitLayout,markers);
}

namespace {
// Collect only requested lines, in file order. Their negative identities can
// never alias the nonnegative Git patch ordinals used by partial actions.
struct ContextLines {
    const QByteArray &bytes;
    std::stop_token stop;
    Patch extra;
    int number=1,offset=0;
    qsizetype retained=0;
    void append(const ContextGap &gap,int start,int count,int hunk)
    {
        if (!count) return;
        const int first=gap.left+start;
        while (number<first+count) {
            if (stop.stop_requested()) throw std::runtime_error("Read cancelled.");
            if (offset>=bytes.size()) throw std::runtime_error("Context changed. Refresh the comparison.");
            auto end=bytes.indexOf('\n',offset);
            if (end<0) end=bytes.size();
            if (number>=first) {
                const auto line=QByteArrayView(bytes).sliced(offset,end-offset);
                retained+=line.size();
                if (retained>4*1024*1024 || extra.rows.size()>=16384)
                    throw std::runtime_error("Use Show entire file to read this much context.");
                if (!line.isValidUtf8()) throw std::runtime_error("This context requires UTF-8.");
                auto text=QString::fromUtf8(line);
                if (text.endsWith('\r')) text.back()=QChar(0x240d);
                extra.rows<<QVariantMap{{"sign"," "},{"line",text},{"left",QString::number(number)},
                    {"right",QString::number(gap.right+number-gap.left)},{"contextId",gap.ordinal},
                    {"ordinal",-number},{"hunk",hunk},{"beginContext",number==first},{"endContext",number==first+count-1}};
            }
            offset=int(end)+1;
            ++number;
        }
    }
};

// Insert context into the two precomputed layouts without re-pairing edits,
// rebuilding highlighted patch rows or changing the original hunk boundaries.
void project(const Patch &base,const Patch &extra,FoldState &state,bool paired)
{
    const auto &original=paired ? base.split : base.rows;
    const auto &context=paired ? extra.split : extra.rows;
    auto &rows=paired ? state.split : state.lines;
    auto &layout=paired ? state.splitLayout : state.unifiedLayout;
    layout=paired ? base.splitLayout : base.unifiedLayout;
    QVariantMap markers;
    rows.clear();
    rows.reserve(original.size()+context.size());
    auto &positions=paired ? state.pairs : state.ordinals;
    positions.reserve(original.size()+1);
    int at=0,next=0;
    auto copyTo=[&](int until) {
        while (at<until) {
            positions<<int(rows.size());
            rows<<original.at(at++);
        }
    };
    auto insert=[&](int count) {
        for (int i=0;i<count;++i) {
            auto &indices=paired ? state.extraPairs : state.extraOrdinals;
            indices.insert(extra.rows.at(next).toMap().value("ordinal").toInt(),int(rows.size()));
            rows<<context.at(next++);
        }
    };
    for (const auto &gap : base.gaps) {
        const auto extent=state.open.value(gap.ordinal);
        const int remaining=gap.count-extent.down-extent.up;
        const int id=paired ? gap.pair : gap.ordinal;
        const bool tail=id==original.size();
        copyTo(id);
        insert(extent.down);
        if (remaining) {
            markers.insert(QString::number(gap.ordinal),marker(gap,remaining,tail));
            if (!tail) copyTo(id+1);
        } else if (!tail) {
            // Navigation still targets this Git hunk after its header disappears.
            positions<<int(rows.size());
            ++at;
        }
        insert(extent.up);
    }
    copyTo(int(original.size()));
    positions<<int(rows.size());
    for (const auto key : {"hunks","blocks","removed","added"}) {
        auto values=layout.value(key).toList();
        for (auto &index : values) index=positions.at(index.toInt());
        layout.insert(key,values);
    }
    layout["columns"]=std::max(layout.value("columns").toInt(),extra.unifiedLayout.value("columns").toInt());
    publish(layout,markers);
}
}

FoldState revealContext(const Patch &patch,FoldState state,int ordinal,const QString &direction,
                        const Preferences &prefs,std::stop_token stop)
{
    if (state.base.isEmpty()) {
        state.base=patch.source.left;
        if (state.base.isEmpty() && !patch.baseBlob.isEmpty())
            state.base=Objects(patch.baseRoot,stop).read({"cat-file","blob",patch.baseBlob},diffInputBudget);
    }
    auto base=patch;
    if (!base.gaps.isEmpty() && base.gaps.last().count<0) {
        auto &tail=base.gaps.last();
        tail.count=std::max(0,lineCount(state.base)-tail.left+1);
    }
    ContextLines lines{state.base,stop};
    for (const auto &gap : std::as_const(base.gaps)) {
        auto extent=state.open.value(gap.ordinal);
        if (gap.ordinal==ordinal) {
            const int remaining=gap.count-extent.down-extent.up;
            if (direction=="close") extent={};
            else if (direction=="up") extent.up+=std::min(step,remaining);
            else if (direction=="down" || (direction=="both" && remaining<=step))
                extent.down+=std::min(step,remaining);
            if (extent.down+extent.up==gap.count) extent={gap.count,0};
            if (extent.down || extent.up) state.open.insert(ordinal,extent);
            else state.open.remove(ordinal);
        }
        if (!extent.down && !extent.up) continue;
        const auto hunk=base.rows.at(std::min(gap.ordinal,int(base.rows.size())-1)).toMap().value("hunk").toInt();
        lines.append(gap,0,extent.down,hunk);
        lines.append(gap,gap.count-extent.up,extent.up,hunk);
    }
    auto &extra=lines.extra;
    const auto &source=base.source;
    decorate(extra,source.left,source.right,source.before,source.after,prefs,stop);
    project(base,extra,state,false);
    project(base,extra,state,true);
    return state;
}
}
