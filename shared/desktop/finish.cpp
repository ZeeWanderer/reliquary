module;
#include <QColor>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVariantMap>
#include <cmath>

module reliquary.finish;

namespace reliquary::finish {
namespace {
double linear(double v)
{
    return v <= 0.04045 ? v/12.92 : std::pow((v+0.055)/1.055,2.4);
}

double luminance(QColor c)
{
    return 0.2126*linear(c.redF()) + 0.7152*linear(c.greenF()) + 0.0722*linear(c.blueF());
}

QColor over(QColor top, QColor bottom)
{
    if (top.alphaF()==1) return top;
    const auto mix = [a=top.alphaF()](float x, float y){ return x*a+y*(1-a); };
    return QColor::fromRgbF(mix(top.redF(),bottom.redF()),mix(top.greenF(),bottom.greenF()),
                            mix(top.blueF(),bottom.blueF()));
}

// Qt's object representation collapses duplicate keys. Count member tokens
// outside strings first, including escaped spellings of the same name.
// The v1 envelope permits just one flat object inside the root.
int memberCount(const QByteArray &bytes)
{
    int depth=0, count=0;
    bool quoted=false, escape=false;
    for (char c : bytes) {
        if (escape) { escape=false; continue; }
        if (quoted && c=='\\') { escape=true; continue; }
        if (c=='"') { quoted=!quoted; continue; }
        if (quoted) continue;
        if (c=='[' || (c=='{' && ++depth>2)) return -1;
        if (c=='}') --depth;
        if (c==':' && ++count>133) return -1;
    }
    return count;
}

QVariantMap rejected(const QString &message) { return {{"error",message}}; }
}

// Preserve the ordered light-on-dark rule for legacy imports. Both
// translucent values are measured independently against the original base.
double lightContrast(QColor ink, QColor support, QColor backing)
{
    return (luminance(over(ink,backing))+0.05)/(luminance(over(support,backing))+0.05);
}

double contrast(QColor ink, QColor support, QColor backing)
{
    if (!ink.isValid() || !support.isValid() || !backing.isValid() || backing.alphaF()!=1) return 0;
    const auto face=over(support,backing);
    const double a=luminance(over(ink,face))+0.05, b=luminance(face)+0.05;
    return a>b ? a/b : b/a;
}

QVariantMap decode(const QByteArray &bytes, const Definition &definition)
{
    if (bytes.size()>byteLimit) return rejected("Finish exceeds 64 KiB.");
    const int count=memberCount(bytes);
    if (count<0 || !bytes.isValidUtf8()) return rejected("Expected a small, flat UTF-8 finish.");
    const auto document=QJsonDocument::fromJson(bytes);
    const auto root=document.object();
    const auto values=root["overrides"].toObject();
    if (!document.isObject() || !root["overrides"].isObject() || root.size()!=5 ||
        count!=root.size()+values.size() || values.size()>128)
        return rejected("Check the finish fields and remove duplicate keys.");
    if (root["version"].toInt()!=1 || root["app"].toString()!=definition.application)
        return rejected("Wrong application or unsupported finish version.");
    const auto base=root["base"].toString(), name=root["name"].toString();
    if (!definition.bases.contains(base)) return rejected("Unknown base finish.");
    static const QRegularExpression unsafe(R"([\p{Cc}\p{Cf}])");
    if (!name.isValidUtf16() || name.trimmed().isEmpty() || name.toUcs4().size()>80 || unsafe.match(name).hasMatch())
        return rejected("Use a plain finish name of 1–80 characters.");

    for (auto it=values.begin(); it!=values.end(); ++it) {
        const auto key=it.key();
        const auto field=definition.fields.constFind(key);
        if (field==definition.fields.cend() || key.size()>64)
            return rejected("Unsupported finish field. Check the list of allowed overrides.");
        if (field->type==Field::Ink) {
            const auto text=it.value().toString();
            if (text.size()!=7 || !text.startsWith('#') || !QColor::isValidColorName(text))
                return rejected(key+" needs an opaque #RRGGBB color.");
        } else {
            const auto number=it.value().toDouble();
            if (!it.value().isDouble() || !std::isfinite(number) || number<field->minimum || number>field->maximum)
                return rejected(QString("%1 requires %2 to %3.").arg(key).arg(field->minimum).arg(field->maximum));
        }
    }
    return {{"base",base},{"name",name},{"overrides",values.toVariantMap()},
            {"source",QString::fromUtf8(document.toJson(QJsonDocument::Compact))}};
}
}
