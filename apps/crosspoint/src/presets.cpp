module;
#include <QJsonObject>
#include <QJsonArray>
#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include <optional>

module crosspoint.profiles;
import crosspoint.effects;
import crosspoint.keycontrols;
import crosspoint.acoustics;
import crosspoint.assignments;
import crosspoint.voice;

namespace crosspoint
{
bool validRgb(const QString &color)
{
    if (color.size() != 7 || !color.startsWith('#'))
        return false;
    for (const auto digit : QStringView(color).sliced(1)) {
        const auto c = digit.unicode();
        if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f') && !(c >= 'A' && c <= 'F'))
            return false;
    }
    return true;
}

bool validPaintField(const QString &field, const QString &color)
{
    static const auto fields = [] {
        QSet<QString> names;
        for (const auto &key : crosspoint::lamps())
            names.insert("k:" + QString::fromLatin1(key.name));
        const auto count = crosspoint::factory().value("groups").toStringList().size();
        for (int i = 0; i < count; ++i)
            names.insert("g:" + QString::number(i));
        return names;
    }();
    return fields.contains(field) && validRgb(color);
}

namespace
{
bool validPaint(const QJsonObject &paint)
{
    for (auto it = paint.begin(); it != paint.end(); ++it) {
        if (!validPaintField(it.key(), it.value().toString()))
            return false;
    }
    return !paint.isEmpty();
}

bool validPreset(Preset kind, const QString &name, QJsonObject fields)
{
    if (kind == Preset::Macro) {
        if (fields.contains("name"))
            return false;
        fields.insert("name", name);
        return actions::macro(fields).has_value();
    }
    if (kind == Preset::GameMode) {
        for (auto it = fields.begin(); it != fields.end(); ++it)
            if (!gameMode::editable(it.key()) || !it.value().toBool())
                return false;
        return !fields.isEmpty();
    }
    if (kind == Preset::Animation)
        return Keyframes::parse(fields).has_value();
    if (kind == Preset::KeySet)
        return validPaint(fields);
    if (kind == Preset::Sensitivity)
        return validSensitivity(fields);
    if (kind == Preset::Voice || kind == Preset::VoiceEffects) {
        // The processing switch belongs to the profile. Applying a style
        // must leave cleanup and the user's bypass choice intact.
        const auto &defaults = voice::defaults();
        int count = 0;
        for (auto it = defaults.cbegin(); it != defaults.cend(); ++it) {
            if (it.key() == "voiceBypass" || it.key().startsWith("voiceFx") != (kind == Preset::VoiceEffects))
                continue;
            if (!voice::valid(it.key(), fields.value(it.key())))
                return false;
            ++count;
        }
        return fields.size() == count;
    }
    if (fields.size() != int(audio::bands.size()))
        return false;
    for (int hz : audio::bands) {
        const int gain = fields.value("eq" + QString::number(hz)).toInt(99);
        if (gain < -12 || gain > 12)
            return false;
    }
    return true;
}
}

bool validSensitivity(const QJsonObject &fields)
{
    const auto levels = fields["levels"].toArray();
    if (fields.size() != 3 || levels.isEmpty() || levels.size() > 5 ||
        !levels.contains(fields["defaultDpi"]) || !levels.contains(fields["shiftDpi"]))
        return false;
    int previous = 0;
    for (const auto &item : levels) {
        const auto dpi = item.toInt();
        if (dpi < 100 || dpi > 25600 || dpi % 50 || dpi <= previous)
            return false;
        previous = dpi;
    }
    return true;
}

bool validPresets(Preset kind, const QJsonObject &collection)
{
    QSet<QString> names;
    for (auto it = collection.begin(); it != collection.end(); ++it) {
        const auto name = it.key();
        const auto folded = name.toCaseFolded();
        if (name.isEmpty() || name.size() > 64 || name != name.trimmed() || names.contains(folded) ||
            !validPreset(kind, name, it.value().toObject()))
            return false;
        names.insert(folded);
    }
    return true;
}

std::optional<QJsonObject> editPreset(Preset kind, QJsonObject collection, const QString &from,
                                      const QString &to, const QJsonObject &fields)
{
    if (!from.isEmpty() && !collection.contains(from))
        return std::nullopt;
    const auto old = collection.take(from);
    if (to.isEmpty()) {
        if (from.isEmpty() || !fields.isEmpty())
            return std::nullopt;
    } else {
        if (collection.contains(to) || (from.isEmpty() && fields.isEmpty()))
            return std::nullopt;
        collection.insert(to, fields.isEmpty() ? old.toObject() : fields);
    }
    if (!validPresets(kind, collection))
        return std::nullopt;
    return collection;
}
} // namespace crosspoint
