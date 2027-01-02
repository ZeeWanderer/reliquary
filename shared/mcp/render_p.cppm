module;
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <stdexcept>
#include <algorithm>
#include <QVariant>

module reliquary.stdio:render_p;
import reliquary.retrieval;

namespace reliquary::mcp {
namespace presentation {
using Object = QJsonObject;
using Array = QJsonArray;

// Ordinary responses are a projection. Clients needing typed values for
// round-trip edits can ask for the complete object on that individual call.
Array catalog(Array tools)
{
    for (auto ref : tools) {
        auto tool=ref.toObject();
        auto schema=tool["inputSchema"].toObject();
        auto properties=schema["properties"].toObject();
        properties["output"]=Object{{"type","string"},{"enum",Array{"text","json"}}};
        if (tool.value("annotations")["readOnlyHint"].toBool())
            properties["result_cursor"]=cursorSchema();
        schema["properties"]=properties;
        tool["inputSchema"]=schema;
        ref=tool;
    }
    return tools;
}

QString literal(QString s)
{
    if (s.isEmpty()) return "\"\"";
    if (s.contains('\n') || s.contains('\r') || s.contains(QChar::Null) || s.contains(" · ") || s.trimmed()!=s) {
        const auto bytes=QJsonDocument(Array{s}).toJson(QJsonDocument::Compact);
        return QString::fromUtf8(bytes.mid(1,bytes.size()-2));
    }
    return s;
}
QString scalar(const QJsonValue &v)
{
    if (v.isString()) return literal(v.toString());
    if (v.isBool()) return v.toBool() ? "yes" : "no";
    if (v.isNull()) return "—";
    return v.toVariant().toString();
}

void lines(QStringList &out,const QString &prefix,const QString &label,const QJsonValue &value,int depth)
{
    if (depth>32) throw std::runtime_error("Select fewer nested fields or request output=json.");
    if (value.isArray()) {
        const auto rows=value.toArray();
        if (rows.isEmpty()) {out << prefix+label+"none"; return;}
        if (std::none_of(rows.begin(),rows.end(),[](const QJsonValue &r){ return r.isArray() || r.isObject(); })) {
            QStringList items;
            for (const auto &row:rows) items << scalar(row);
            out << prefix+label+items.join(", ");
            return;
        }
        if (!label.isEmpty()) out << prefix+label.chopped(1);
        for (const auto &row:rows) lines(out,prefix+"  ","- ",row,depth+1);
        return;
    }
    if (!value.isObject()) { out << prefix+label+scalar(value); return; }
    auto item=value.toObject();
    QStringList parts;
    for (auto key:{"title","name","profile","work_id","id","revision","library_id","generation","outcome"}) {
        const auto v=item.value(key);
        if (!v.isUndefined() && !v.isObject() && !v.isArray()) {
            parts << ((QString(key)=="title" || QString(key)=="name") ? scalar(v) : QString(key)+"="+scalar(v));
            item.remove(key);
        }
    }
    for (const auto &key:item.keys()) {
        const auto v=item.value(key);
        if (v.isObject() || v.isArray() || key=="cursor") continue;
        parts << literal(key)+"="+scalar(v);
        item.remove(key);
    }
    if (!parts.isEmpty() || !label.isEmpty())
        out << prefix+label+(parts.isEmpty() && item.isEmpty() ? "none" : parts.join(" · "));
    const auto indent=label.isEmpty() ? prefix : prefix+"  ";
    const auto cursor=item.take("cursor");
    for (auto it=item.constBegin();it!=item.constEnd();++it)
        lines(out,indent,literal(it.key())+" ",it.value(),depth+1);
    if (!cursor.isUndefined()) out << indent+"cursor="+scalar(cursor);
}

QString render(const QString &scope,const Object &arguments,const Object &data,bool readOnly)
{
    QStringList rows;
    lines(rows,{},{},data,0);
    const auto text=rows.join('\n');
    if (!readOnly) return text; // Never invite replay of an effect to obtain its receipt.
    const auto bytes=text.toUtf8();
    Page page(scope,arguments,bytes,"result_cursor");
    const auto first=page.position();
    if (first>bytes.size()) throw std::runtime_error("Repeat without result_cursor.");
    int end=std::min<int>(bytes.size(),first+11600);
    if (end==bytes.size()) return QString::fromUtf8(bytes.sliced(first));
    const int line=bytes.lastIndexOf('\n',end-1);
    if (line>=first+5800) end=line+1;
    while ((static_cast<unsigned char>(bytes[end])&0xc0)==0x80) --end;
    return QString::fromUtf8(bytes.sliced(first,end-first))+
        "\nContinues. Repeat the same read with result_cursor="+page.after(QString::number(end));
}
}
}
