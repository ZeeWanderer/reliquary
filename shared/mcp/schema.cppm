module;
#include <QJsonObject>

export module reliquary.schema;

export namespace reliquary::mcp {
enum class Text { Literal, Trimmed };
void validate(const QJsonObject &arguments, const QJsonObject &schema, Text text);
}
