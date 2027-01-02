module;
#include <QJsonObject>
#include <QString>
#include <QVariantList>

export module crosspoint.device_names;

export namespace crosspoint
{
// Local display names never participate in hardware matching, profile keys
// or access grants. The 21 UTF-16 unit limit matches the desktop name field.
inline bool validDeviceName(const QString &name)
{
    if (name.isEmpty() || name.size() > 21 || name != name.trimmed() || !name.isValidUtf16())
        return false;
    // Check whole code points, including supplementary format characters.
    // Keep emoji sequences intact but require a base for joiners and marks.
    bool visible = false;
    for (qsizetype i = 0; i < name.size(); ++i) {
        const auto c = name.at(i);
        const char32_t point = c.isHighSurrogate() ? QChar::surrogateToUcs4(c, name.at(++i)) : c.unicode();
        const auto category = QChar::category(point);
        if (category == QChar::Other_Control || category == QChar::Separator_Line ||
            category == QChar::Separator_Paragraph || (category == QChar::Other_Format && point != 0x200d))
            return false;
        if (point != 0x200d && !QChar::isSpace(point) && !QChar::isMark(point))
            visible = true;
    }
    return visible;
}

inline QString deviceName(const QJsonObject &names, const QString &id, const QString &fallback = {})
{
    const auto name = names.value(id).toString();
    return validDeviceName(name) ? name : fallback;
}

inline void labelDevices(QVariantList &devices, const QJsonObject &names)
{
    for (auto &item : devices) {
        auto unit = item.toMap();
        const auto model = unit.value("model", unit.value("name")).toString();
        unit.insert("model", model);
        unit.insert("name", deviceName(names, unit.value("uid").toString(), model));
        item = unit;
    }
}
} // namespace crosspoint
