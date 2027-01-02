module;
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <limits>
#include <cmath>
#include <stdexcept>

module reliquary.schema;

namespace reliquary::mcp {
namespace {
using Object = QJsonObject;
[[noreturn]] void fail(const QString &message) { throw std::runtime_error(message.toStdString()); }

// Validate the vocabulary used by both published tool lists before dispatch.
void check(const QJsonValue &v, const Object &s, QString path, Text text)
{
    // The empty JSON Schema accepts any value. A field-dependent payload
    // (for example a color or DPI table) is checked by its domain validator.
    if (s.isEmpty())
        return;
    const auto type = s["type"].toString();
    const auto invalid = [&] { fail("Invalid " + path + " (expected " + type + "). Check the tool schema."); };
    if (type == "object") {
        if (!v.isObject()) invalid();
        const auto obj = v.toObject(), props = s["properties"].toObject();
        for (const auto key : s["required"].toArray())
            if (!obj.contains(key.toString())) fail("Missing " + path + "." + key.toString());
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            if (!props.contains(it.key())) fail("Unknown field " + path + "." + it.key().left(80));
            check(it.value(), props[it.key()].toObject(), path + "." + it.key(), text);
        }
    } else if (type == "array") {
        const auto a = v.toArray();
        if (!v.isArray() || a.size() < s["minItems"].toInt() || a.size() > s["maxItems"].toInt(std::numeric_limits<int>::max())) invalid();
        QSet<QJsonValue> seen;
        for (int i = 0; i < a.size(); ++i) {
            check(a[i], s["items"].toObject(), path + QString("[%1]").arg(i), text);
            if (s["uniqueItems"].toBool()) {
                if (seen.contains(a.at(i))) fail("Duplicate value in " + path);
                seen.insert(a.at(i));
            }
        }
    } else if (type == "string") {
        const auto str = v.toString();
        const auto length = text == Text::Trimmed ? str.trimmed().size() : str.size();
        if (!v.isString() || (text == Text::Trimmed && str.contains(QChar::Null)) ||
            length < s["minLength"].toInt() || str.size() > s["maxLength"].toInt(1048576) ||
            (s.contains("pattern") && !QRegularExpression(s["pattern"].toString()).match(str).hasMatch()))
            invalid();
        if (s.contains("enum") && !s["enum"].toArray().contains(v))
            fail("Choose " + path + " from " + s["enum"].toVariant().toStringList().join(", "));
    } else if (type == "integer") {
        const auto n=v.toDouble();
        if (!v.isDouble() || std::trunc(n)!=n ||
            (s.contains("minimum") && n<s["minimum"].toDouble()) ||
            (s.contains("maximum") && n>s["maximum"].toDouble())) invalid();
    } else if (type != "boolean" || !v.isBool())
        invalid();
}
}

void validate(const Object &arguments, const Object &schema, Text text)
{
    check(arguments, schema, "arguments", text);
}
}
