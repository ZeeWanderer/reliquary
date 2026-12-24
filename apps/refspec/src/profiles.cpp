module;
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QVariant>
#include <cmath>
#include <stdexcept>

module refspec.git;

namespace refspec {
namespace {
QString color(const QVariant &value)
{
    static const QRegularExpression valid("^#(?:[a-fA-F0-9]{6}|[a-fA-F0-9]{8})$");
    const auto text=value.toString();
    if (!valid.match(text).hasMatch()) throw std::runtime_error("Use #RRGGBB or #AARRGGBB colors.");
    return text;
}

QVariantMap palette(const QVariantMap &data)
{
    QVariantMap theme;
    const auto colors=data.value("BasicColors").toMap();
    for (auto key : {"Window","WindowBorder","Toolbar","FG1","SystemAccentColor","Diff.AddedBG","Diff.DeletedBG"})
        if (colors.contains(key)) theme[key]=color(colors[key]);
    const auto supplied=data.value("GraphColors").toList();
    if (supplied.size()>128) throw std::runtime_error("Choose at most 128 graph colors.");
    if (!supplied.isEmpty()) {
        QStringList lines;
        for (const auto &entry : supplied) lines<<color(entry);
        theme["graph"]=lines;
    }
    if (data.contains("GraphPenThickness")) {
        const auto width=data.value("GraphPenThickness").toDouble();
        if (!std::isfinite(width) || width<0.5 || width>4)
            throw std::runtime_error("Graph line width must be between 0.5 and 4.");
        theme["pen"]=width;
    }
    if (theme.isEmpty()) throw std::runtime_error("No supported colors or graph settings in this theme.");
    QStringList ignored;
    for (const auto &key : colors.keys()) if (!theme.contains(key)) ignored<<key;
    for (const auto &key : data.keys())
        if (key!="BasicColors" && key!="GraphColors" && key!="GraphPenThickness") ignored<<key;
    return {{"themeOverrides",theme},{"ignored",ignored}};
}

QVariantMap prefixes(const QVariantList &data)
{
    if (data.isEmpty() || data.size()>128) throw std::runtime_error("Expected a list of 1 to 128 commit types.");
    QVariantList types;
    QStringList names;
    for (const auto &entry : data) {
        const auto row=entry.toMap();
        const auto type=row.value("Type").toString().trimmed();
        const auto insert=row.value("PrefillShortDesc").toString();
        static const QRegularExpression valid("^[^\\s,():!]{1,48}$");
        if (!valid.match(type).hasMatch() || names.contains(type) || insert.size()>256 || insert.contains('\n'))
            throw std::runtime_error("Check each unique Type and optional PrefillShortDesc.");
        names<<type;
        types<<QVariantMap{{"type",type},{"name",row.value("Name").toString().left(80)},
                          {"description",row.value("Description").toString().left(256)},{"prefill",insert}};
    }
    return {{"conventional",names.join(", ")},{"commitTypes",types}};
}
}

// Read user-selected files only once. Store normalized data in the draft so a
// missing drive will never block opening a repository or showing a menu.
QVariantMap loadProfile(const QString &kind,const QString &path)
{
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly))
        throw std::runtime_error("Cannot read the selected file.");
    constexpr int limit=512*1024;
    const auto bytes=file.read(limit+1);
    if (bytes.size()>limit || file.error()!=QFile::NoError)
        throw std::runtime_error("Choose a readable JSON file up to 512 KiB.");
    QJsonParseError error;
    const auto json=QJsonDocument::fromJson(bytes,&error);
    if (error.error!=QJsonParseError::NoError) throw std::runtime_error("Invalid JSON in the selected file.");
    if (kind=="conventional") return prefixes(json.toVariant().toList());
    if (kind=="themeOverrides") return palette(json.toVariant().toMap());
    throw std::runtime_error("Unknown import format.");
}
}
