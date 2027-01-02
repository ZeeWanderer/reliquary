module;
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <stdexcept>
#include <utility>

module crosspoint.inspection:preset_p;
import :revision_p;
import crosspoint.animations;
import crosspoint.effects;
import crosspoint.keycontrols;
import crosspoint.profiles;

namespace crosspoint::inspection
{
namespace
{
constexpr std::pair<const char *, Preset> collections[] = {
    {"keySets", Preset::KeySet}, {"gameMode", Preset::GameMode}, {"animations", Preset::Animation},
    {"sensitivity", Preset::Sensitivity}, {"equalizers", Preset::Equalizer}, {"voices", Preset::Voice},
    {"voiceEffects", Preset::VoiceEffects}, {"macros", Preset::Macro}};

QJsonObject profileValues(Preset kind, const QJsonObject &fields)
{
    if (kind == Preset::Sensitivity)
        return {{"dpi", fields}};
    if (kind == Preset::Animation)
        return {{"pattern", fields}};
    if (kind != Preset::GameMode)
        return fields;

    // A saved allow can override a block inherited from Defaults.
    QJsonObject values;
    for (const auto &key : lamps()) {
        const auto code = QString::fromLatin1(key.name);
        if (gameMode::editable(code))
            values.insert("block:" + code, fields.contains(code));
    }
    return values;
}

QJsonObject definition(Preset kind, const QJsonObject &values)
{
    if (kind == Preset::Sensitivity || kind == Preset::Animation) {
        if (values.size() != 1)
            return {};
        return values.value(kind == Preset::Sensitivity ? "dpi" : "pattern").toObject();
    }
    if (kind == Preset::GameMode) {
        QJsonObject result;
        for (auto it = values.begin(); it != values.end(); ++it) {
            if (!it.key().startsWith("block:") || !gameMode::editable(it.key().sliced(6)) || !it.value().isBool())
                return {};
            if (it.value().toBool())
                result.insert(it.key().sliced(6), true);
        }
        return result;
    }
    return values;
}

QString presetRevision(const QJsonObject &collection, QJsonObject request)
{
    request.remove("revision");
    return revisionOf({{"presets", collection}, {"request", request}});
}

QJsonObject changePreset(const QString &directory, Preset kind, const QJsonObject &before,
                         const QJsonObject &args, bool apply)
{
    const auto op = args.value("op").toString();
    const auto name = args.value("name").toString();
    const bool duplicate = op == "duplicate";
    const bool builtIn = args.value("kind") == "builtInAnimations";
    if (builtIn && !duplicate)
        throw std::runtime_error("Built-in animations are read-only. Use duplicate to make an editable animation.");
    const bool write = op == "create" || op == "replace";
    if (write != args.contains("values") || (op == "rename" || duplicate) != args.contains("to"))
        throw std::runtime_error("Use values for create and replace, to for duplicate and rename, and neither for delete.");
    auto checked = args;
    QJsonObject fields;
    if (duplicate) {
        fields = builtIn ? animations::create(name) : before.value(name).toObject();
        if (fields.isEmpty())
            throw std::runtime_error("Unknown source preset. Check list_presets for the exact name.");
        // The editable collection already covers saved sources. A template
        // can change independently of that collection between app builds.
        if (builtIn)
            checked.insert("template", fields);
    } else if (write) {
        fields = definition(kind, args.value("values").toObject());
    }
    const auto revision = presetRevision(before, checked);
    if (apply && args.value("revision") != revision)
        throw std::runtime_error("Stale collection or different preset edit. Preview the change again.");
    if (write && fields.isEmpty())
        throw std::runtime_error("Supply a complete preset in the same format as read_preset fields.");
    const auto from = op == "create" || duplicate ? QString{} : name;
    const auto to = op == "delete" ? QString{} : args.value("to").toString(name);
    const auto after = editPreset(kind, before, from, to, fields);
    if (!after)
        throw std::runtime_error("Cannot edit this preset. Check the exact name, duplicate names and all required fields.");

    const auto describe = [&](const QJsonObject &data, const QString &key) -> QJsonValue {
        if (key.isEmpty())
            return QJsonValue::Null;
        return QJsonObject{{"name", key}, {"fields", profileValues(kind, data.value(key).toObject())}};
    };
    const bool changed = before != *after;
    const auto destination = builtIn ? QJsonValue("animations") : args.value("kind");
    QJsonObject result{{"kind", destination}, {"op", op}, {"before", describe(before, from)},
                       {"after", describe(*after, to)}, {"revision", revision}, {"changed", changed}, {"saved", false}};
    if (duplicate)
        result.insert("source", QJsonObject{{"kind", args.value("kind")}, {"name", name}});
    if (changed) {
        QJsonObject undo{{"kind", destination}, {"name", to.isEmpty() ? from : to},
                         {"op", from.isEmpty() ? "delete" : op == "delete" ? "create" : op}};
        if (op == "rename")
            undo.insert("to", from);
        if (op == "delete" || op == "replace") {
            const auto old = before.value(from).toObject();
            const auto values = profileValues(kind, old);
            if (definition(kind, values) != old)
                throw std::runtime_error("Cannot safely restore the previous preset through this interface.");
            undo.insert("values", values);
        }
        undo.insert("revision", presetRevision(*after, undo));
        requireReplayable(undo);
        if (apply) {
            if (!savePresets(directory, kind, before, *after))
                throw std::runtime_error("Cannot save this collection. Check for concurrent edits and retry.");
            result.insert("undo", undo);
            result.insert("saved", true);
            return result;
        }
    }
    if (readPresets(directory, kind) != before)
        throw std::runtime_error("Preset collection changed while reading. Preview again.");
    return result;
}
}

QJsonObject presets(const QString &directory, const QString &tool, const QJsonObject &args)
{
    QJsonObject result;
    QJsonArray unreadable;
    if (tool == "list_presets")
        result.insert("builtInAnimations", QJsonArray::fromStringList(animations::names()));
    if (tool == "read_preset" && args.value("kind") == "builtInAnimations") {
        const auto name = args.value("name").toString();
        const auto draft = animations::create(name);
        if (draft.isEmpty())
            throw std::runtime_error("Unknown built-in animation. Use list_presets for the exact name.");
        return {{"name", name}, {"kind", "builtInAnimations"}, {"fields", profileValues(Preset::Animation, draft)}};
    }
    for (const auto &[name, kind] : collections) {
        if (tool == "list_presets") {
            if (auto data = readPresets(directory, kind))
                result.insert(name, QJsonArray::fromStringList(data->keys()));
            else
                unreadable.append(name);
            continue;
        }
        const bool builtIn = kind == Preset::Animation && args.value("kind") == "builtInAnimations";
        if ((!builtIn && args.value("kind") != name) || kind == Preset::Macro)
            continue;
        const auto data = readPresets(directory, kind);
        if (!data)
            throw std::runtime_error("Cannot read the preset collection. Repair it before editing.");
        if (tool == "preview_preset" || tool == "apply_preset")
            return changePreset(directory, kind, *data, args, tool == "apply_preset");
        const auto preset = args.value("name").toString();
        if (!data->contains(preset))
            throw std::runtime_error("Cannot read this preset. Check list_presets for the exact name.");
        return {{"name", preset}, {"kind", name}, {"fields", profileValues(kind, data->value(preset).toObject())}};
    }
    if (tool != "list_presets")
        throw std::runtime_error("Unknown or unavailable preset collection.");
    return {{"presets", result}, {"unreadable", unreadable}};
}
} // namespace crosspoint::inspection
