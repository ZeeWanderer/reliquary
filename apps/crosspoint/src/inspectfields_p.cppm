module;
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include <stdexcept>

module crosspoint.inspection:fields_p;
import crosspoint.assignments;
import crosspoint.effects;
import crosspoint.gamestate;
import crosspoint.keycontrols;
import crosspoint.profiles;
import crosspoint.typing;

namespace crosspoint::inspection
{
QJsonObject macroSummary(const QJsonObject &definition)
{
    const auto macro = actions::macro(definition);
    if (!macro)
        return {{"type", "invalid"}};
    const auto steps = macro->press.size() + macro->hold.size() + macro->release.size();
    return {{"type", "macro"}, {"mode", definition.value("mode")}, {"steps", steps},
            {"usesText", actions::usesText(*macro)},
            {"usesLaunch", actions::usesLaunch(*macro)}};
}

bool commandField(const QString &field)
{
    if (!field.startsWith("cmd:") || field.size() > 48 || field.contains('/'))
        return false;
    const auto name = field.sliced(4);
    if (name.isEmpty() || name != name.trimmed() || !name.isValidUtf16())
        return false;
    for (const auto c : name)
        if (c.category() == QChar::Other_Control || c == QChar::LineSeparator || c == QChar::ParagraphSeparator)
            return false;
    return true;
}

// A variant uses the owning game's catalog, but keeps its own overrides.
// Only the matching overlay should be visible to the inspector and batch editor.
struct GameFields {
    QString panel;
    QVariantMap commands, categories, labels;

    GameFields(const QString &directory, const QJsonObject &index, const QString &profile)
    {
        const auto games = index.value("games").toObject();
        if (games.contains(profile)) {
            const auto application = games.value(gameOwner(index, profile)).toString();
            panel = game::linkKey(application);
            const auto revision = commandRevision(index, application);
            const auto book = readCommands(directory, revision);
            if (!revision.isEmpty() && book.isEmpty())
                throw std::runtime_error("Command catalog unavailable. Reattach or disconnect it in Commands.");
            commands = commandDefaults(application, book);
            categories = commandCategories(application, book);
            labels = book.value("labels").toObject().toVariantMap();
        } else if (profile != "Defaults" && profile != "Desktop") {
            throw std::runtime_error("Unknown profile. Use list_profiles for exact names.");
        }
    }

    QString overlay(const QString &field) const
    {
        // Multiple games can share a report format and its options.
        // Prefer the profile's source regardless of registration order.
        QString other;
        for (const auto &source : game::catalog().all()) {
            if (!source.defaults().contains(field))
                continue;
            if (source.key == panel)
                return panel;
            other = source.key;
        }
        return other;
    }

    bool available(const QString &field) const
    {
        if (field.startsWith("cmd:"))
            return !commands.isEmpty();
        if (field.startsWith("cmd@") || field == "commandLighting" || field.startsWith("cmdColor:"))
            return commands.contains(field);
        const auto name = overlay(field);
        return name.isEmpty() || name == panel;
    }
};

namespace
{
const QSet<QString> &keyNames()
{
    static const auto names = [] {
        QSet<QString> keys;
        for (const auto &key : lamps())
            keys.insert(QString::fromLatin1(key.name));
        return keys;
    }();
    return names;
}

bool knownField(const QString &field, const QVariantMap &values, bool stored)
{
    if (values.contains(field) || typing::rest(field))
        return true;
    if (field.startsWith("block:"))
        return gameMode::editable(field.sliced(6));
    if (field.startsWith("k:"))
        return keyNames().contains(field.sliced(2));
    if (field.startsWith("g:")) {
        static const auto count = factory().value("groups").toStringList().size();
        const auto group = field.sliced(2).toInt();
        return group >= 0 && group < count && field == "g:" + QString::number(group);
    }
    // Custom command names come from the saved profile. A query alone
    // cannot invent a command or look up an arbitrary device path.
    return stored && commandField(field);
}

QJsonValue assignment(const QString &field, const QJsonValue &raw)
{
    if (raw.isObject()) {
        const auto object = raw.toObject();
        if (macroReference(object))
            return object;
        return macroSummary(object);
    }
    const auto code = raw.toString();
    if (const auto id = actions::shortcutId(code); !id.isEmpty())
        return QJsonObject{{"type", "shortcut"}, {"id", id}};
    if (actions::valid(field, code))
        return code;
    return QJsonObject{{"type", "invalid"}};
}

// Use the same projection for effective values and shadowed edits. A
// malformed value never falls through to a raw object or free-form string.
QJsonValue summary(const QString &field, const QJsonValue &raw, bool frames)
{
    const QJsonObject invalid{{"type", "invalid"}};
    const auto panel = panelFor(field);
    if (field == actions::shiftField(true) || field == actions::shiftField(false))
        return raw.isBool() ? raw : QJsonValue(invalid);
    if (panel == "assignments" || panel == "buttons")
        return assignment(field, raw);
    const auto object = raw.toObject();
    if (importedCommand(field) && raw == "") return QJsonValue::Null;
    if (!validProfileValue(field, raw))
        return invalid;
    if (field == "pattern" && raw.isObject() && !frames) {
        return QJsonObject{{"type", "animation"}, {"frames", int(object.value("frames").toArray().size())},
                           {"direction", object.value("direction")}, {"speed", object.value("speed")}};
    }
    if (field == "sampler") {
        return QJsonObject{{"type", "sampler"}, {"regions", int(object.value("regions").toArray().size())},
                           {"keys", int(object.value("keys").toObject().size())}};
    }
    return raw;
}

QVariantMap paletteFields(const QJsonObject &fields, const QString &prefix)
{
    QVariantMap result;
    for (auto it = fields.begin(); it != fields.end(); ++it) {
        if (!it.key().startsWith(prefix))
            continue;
        const auto field = it.key().sliced(prefix.size());
        if (field == "pattern" && it.value().isObject())
            result.insert(field, "animation");
        else if (panelFor(field) == "lighting" || field == "commandLighting" ||
                 field.startsWith("cmd:") || importedCommand(field) || field.startsWith("cmdColor:")) {
            // Keep malformed paint present so a fallback cannot masquerade
            // as a valid local color. Avoid expanding nested payloads.
            const bool nested = it.value().isObject() || it.value().isArray();
            result.insert(field, nested ? QVariant{} : it.value().toVariant());
        }
    }
    return result;
}
}

QJsonObject inspectFields(const GameFields &gameFields, const QString &profile, const QString &device, const QJsonObject &index,
                          const QJsonObject &local, const QJsonObject &active, const QJsonObject &defaults,
                          const QStringList &fields, bool frames, bool includeUnbound = false)
{
    const auto prefix = device + "/";
    auto names = fields;
    if (names.isEmpty()) {
        for (const auto *layer : {&local, &active, &defaults})
            for (auto it = layer->begin(); it != layer->end(); ++it)
                if (it.key().startsWith(prefix) && it.key() != prefix + "syncLighting")
                    names.append(it.key().sliced(prefix.size()));
    }
    names.removeDuplicates();
    if (names.isEmpty())
        return {};

    static const auto catalog = factory();
    const auto &commands = gameFields.commands;
    auto values = catalog.value("values").toMap();
    values.insert(commands);
    const auto keys = catalog.value("keys").toMap();
    const auto locks = index.value("locks").toObject();
    const auto effective = [&](const QString &field) {
        const auto key = prefix + field;
        if (active.contains(key))
            return active.value(key);
        if (defaults.contains(key))
            return defaults.value(key);
        if (field.startsWith("block:"))
            return QJsonValue(false);
        return QJsonValue::fromVariant(values.value(field));
    };
    const auto stored = [&](const QString &field) {
        return active.contains(prefix + field) || defaults.contains(prefix + field);
    };
    const auto mode = effective("typing").toString();
    const auto &reaction = typing::fields(mode);
    const auto background = effective("pattern") == "starlight" ? QStringLiteral("skyColor")
        : effective("pattern") == "keyboardRipple" ? QStringLiteral("rippleColor")
        : mode != "off" && stored(reaction.rest) ? reaction.rest : QStringLiteral("baseColor");
    QVariantMap palette;
    QJsonObject result;
    for (const auto &field : names) {
        if (!gameFields.available(field)) {
            if (fields.isEmpty())
                continue;
            throw std::runtime_error("Unavailable game setting. Use list_fields for this profile.");
        }
        const auto key = prefix + field;
        if (includeUnbound && !commands.isEmpty() && commandField(field) && !values.contains(field) &&
            !local.contains(key) && !stored(field)) {
            result.insert(field, QJsonValue::Null);
            continue;
        }
        if (!knownField(field, values, local.contains(key) || stored(field)))
            throw std::runtime_error("Unknown Crosspoint field.");
        const auto owner = editOwner(index, profile, key);
        const auto panel = panelFor(field);
        QString origin = field;
        auto raw = effective(field);
        const bool paint = field.startsWith("k:") || field.startsWith("g:");
        bool categoryColor = false;
        QJsonObject info;
        if (paint || typing::rest(field) || typing::press(field)) {
            if (palette.isEmpty())
                palette = keyPalette(paletteFields(defaults, prefix), paletteFields(active, prefix), commands, gameFields.categories);
            if (paint) {
                raw = QJsonValue::fromVariant(palette.value("colors").toMap().value(field, palette.value("background")));
                info.insert("painted", palette.value("painted").toMap().contains(field));
                const auto group = field.startsWith("k:") ? keys.value(field.sliced(2)).toList() : QVariantList{};
                const auto groupField = group.isEmpty() ? QString{} :
                    "g:" + group.first().toMap().value("group").toString();
                const auto category = palette.value("categories").toMap().value(field).toString();
                // Follow keyPalette's precedence by presence, even when
                // adjacent layers chose exactly the same RGB value.
                if (!active.contains(key)) {
                    if (!groupField.isEmpty() && active.contains(prefix + groupField))
                        origin = groupField;
                    else if (!defaults.contains(key)) {
                        if (!groupField.isEmpty() && defaults.contains(prefix + groupField))
                            origin = groupField;
                        else if (!category.isEmpty()) {
                            categoryColor = true;
                            origin = "cmdColor:" + category;
                        } else
                            origin = background;
                    }
                }
            } else {
                raw = QJsonValue::fromVariant(palette.value(field));
                if (typing::rest(field) && !stored(field))
                    origin = "baseColor";
            }
        }
        const auto sourceKey = prefix + origin;
        const bool assigned = active.contains(sourceKey);
        const bool inherited = !assigned && !categoryColor && defaults.contains(sourceKey);
        const bool builtIn = !assigned && !inherited;
        const auto source = assigned ? editOwner(index, profile, sourceKey)
                                    : inherited ? QStringLiteral("Defaults") : QStringLiteral("factory");
        const auto value = summary(field, raw, frames);
        if (gameFields.labels.contains(origin))
            info.insert("label", gameFields.labels.value(origin).toString());
        info.insert("value", value);
        info.insert("source", source);
        info.insert("sourceField", origin);
        info.insert("builtIn", builtIn);
        info.insert("editOwner", owner);
        if (!panel.isEmpty() && profile != "Defaults" && locks.contains(prefix + panel))
            info.insert("locked", true);
        if (local.contains(key)) {
            info.insert("local", local.value(key) == raw ? value : summary(field, local.value(key), frames));
            if (owner != profile)
                info.insert("hidden", true);
        }
        if ((panel == "assignments" || panel == "buttons") && value.isString())
            info.insert("label", actions::label(value.toVariant()));
        result.insert(field, info);
    }
    return result;
}
}
