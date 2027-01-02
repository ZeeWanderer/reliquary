module;
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <string_view>

export module crosspoint.mousebuttons;

export namespace crosspoint::mousebuttons
{
// G502 X LIGHTSPEED (C098 / 409F). Each 8110 report bit indexes the
// volatile mapping, independently of its HID output usage. G numbers
// are printed legends, not indices. Wheel rotation is a separate input.
struct Control {
    const char *field;
    const char *label;
    const char *fallback;
    int slot;
    const char *location = nullptr;
    constexpr bool rotation() const { return slot < 0; }
    constexpr int bit() const { return rotation() ? 0 : 1 << slot; }
};

// Editor order. The software map reports button positions, so passing
// through slot 6 produces HID Button 6 even though G5 means Forward
// (Button 5). Route the named defaults through the same bindings as edits.
// G9 cycles hardware slots only in onboard mode. Keep it silent in software
// until assigned. Passing slot 9 through would send an unrelated HID click.
inline constexpr Control controls[] = {
    {"g8", "G8", "up", 9, "Front DPI"}, {"g7", "G7", "down", 10, "Rear DPI"},
    {"g6", "G6", "shift", 4, "Paddle"},
    {"g4", "G4", "mouse:back", 3, "Rear thumb"}, {"g5", "G5", "mouse:forward", 5, "Front thumb"},
    {"g9", "G9", "off", 8, "Behind wheel"},
    {"g3", "G3", "mouse:middle", 2, "Wheel press"}, {"tiltLeft", "Tilt left", "wheel:left", 6},
    {"tiltRight", "Tilt right", "wheel:right", 7},
};
inline constexpr int slotCount = 11;
// Feature 2121 reports motion, never a held button or an 8110 map index.
inline constexpr Control scrollUp{"scrollUp", "Scroll up", "native", -1};
inline constexpr Control scrollDown{"scrollDown", "Scroll down", "native", -2};
inline constexpr Control rotationInputs[]{scrollUp, scrollDown};
inline constexpr int available = [] {
    int mask = 0;
    for (const auto &control : controls)
        mask |= control.bit();
    return mask;
}();
static_assert(available == ((1 << slotCount) - 1) - 3);

inline constexpr int defaults = [] {
    int mask = 0;
    for (const auto &control : controls)
        if (std::string_view(control.fallback) != "native")
            mask |= control.bit();
    return mask;
}();

inline const Control *find(const QString &field)
{
    for (const auto &control : controls)
        if (field == QLatin1StringView(control.field))
            return &control;
    for (const auto &control : rotationInputs)
        if (field == QLatin1StringView(control.field))
            return &control;
    return nullptr;
}

inline const Control *binding(const QString &field)
{
    return find(field.startsWith("layer:") ? field.sliced(6) : field);
}

inline bool rotation(const QString &field)
{
    const auto *control = binding(field);
    return control && control->rotation();
}

inline bool allowsLayer(const QVariant &primary, const QString &field = {})
{
    // Native slots already sent their HID event before the report reached us.
    // A diverted wheel replays native motion itself, including on Primary.
    return rotation(field) || (primary != "native" && primary != "layer");
}

inline QStringList fields(bool wheel = true)
{
    QStringList result;
    for (const auto &control : controls)
        result.append(QString::fromLatin1(control.field));
    if (wheel)
        for (const auto &control : rotationInputs)
            result.append(QString::fromLatin1(control.field));
    return result;
}

inline int assigned(const QVariantMap &values)
{
    int mask = 0;
    for (const auto &control : controls)
        if (values.value(control.field, control.fallback) != "native")
            mask |= control.bit();
    return mask;
}
}
