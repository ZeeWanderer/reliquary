module;
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMap>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QUuid>
#include <QVariantMap>
#include <functional>
#include <optional>

module crosspoint.profiles;
import crosspoint.assignments;
import crosspoint.mousebuttons;

namespace crosspoint
{
bool macroId(const QString &id)
{
    const QUuid uuid(id);
    return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id;
}

QString macroLibrary(const QJsonObject &index, const QString &profile)
{
    if (index.contains("variantOf") && !index.value("variantOf").isObject())
        return {};
    const auto owner = gameOwner(index, profile);
    const auto games = index.value("games").toObject();
    const auto variants = index.value("variantOf").toObject();
    if (owner.isEmpty() || variants.contains(owner))
        return {};
    if (profile == "Defaults" || profile == "Desktop") {
        if (owner != profile)
            return {};
    } else if (profile.isEmpty() || !games.value(profile).isString() || !games.value(owner).isString() ||
               owner == "Defaults" || owner == "Desktop" || (owner != profile && games.value(profile) != "")) {
        return {};
    }

    const auto libraries = index.value("macroLibraries").toObject();
    const auto id = libraries.value(owner).toString();
    if (!macroId(id))
        return {};
    // A library belongs to exactly one application. Variants share its
    // owner's mapping and cannot grant a second application access.
    for (auto it = libraries.begin(); it != libraries.end(); ++it)
        if (it.key() != owner && it.value() == id)
            return {};
    return id;
}

bool validMacroLibrary(const QJsonObject &entries)
{
    QSet<QString> names;
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        const auto definition = it.value().toObject();
        const auto name = definition.value("name").toString().toCaseFolded();
        if (!macroId(it.key()) || names.contains(name) || !actions::macro(definition))
            return false;
        names.insert(name);
    }
    return true;
}

namespace
{
constexpr qsizetype maxBytes = 16 * 1024 * 1024;

QString libraryPath(const QString &directory, const QString &library)
{
    if (directory.isEmpty() || !macroId(library))
        return {};
    // The XDG settings root itself can be redirected. Keep everything
    // below it inside that root, including the lock used by writers.
    const QFileInfo root(directory);
    if (root.exists() && !root.isDir())
        return {};
    const QFileInfo folder(directory + "/macros");
    if (folder.isSymLink() || (folder.exists() && !folder.isDir()))
        return {};
    const auto path = folder.filePath() + "/" + library + ".json";
    const QFileInfo file(path);
    if (file.isSymLink() || (file.exists() && !file.isFile()))
        return {};
    return path;
}

bool acquire(QLockFile &lock, const QString &path)
{
    const QFileInfo info(path + ".lock");
    return !info.isSymLink() && (!info.exists() || info.isFile()) && lock.tryLock();
}
}

std::optional<QJsonObject> readMacroLibrary(const QString &directory, const QString &library)
{
    const auto path = libraryPath(directory, library);
    if (path.isEmpty())
        return std::nullopt;
    QFile file(path);
    if (!file.exists())
        return QJsonObject{};
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const auto bytes = file.read(maxBytes + 1);
    if (file.error() != QFile::NoError || bytes.size() > maxBytes)
        return std::nullopt;
    const auto data = QJsonDocument::fromJson(bytes).object();
    if (data.size() != 2 || data.value("version").toInt() != 1 || !data.value("entries").isObject())
        return std::nullopt;
    const auto entries = data.value("entries").toObject();
    return validMacroLibrary(entries) ? std::optional{entries} : std::nullopt;
}

bool saveMacroLibrary(const QString &directory, const QString &library,
                      const QJsonObject &before, const QJsonObject &after)
{
    const auto path = libraryPath(directory, library);
    if (path.isEmpty() || !validMacroLibrary(after))
        return false;
    const QJsonObject data{{"version", 1}, {"entries", after}};
    const auto bytes = QJsonDocument(data).toJson(QJsonDocument::Compact);
    if (bytes.size() > maxBytes ||
        !QDir().mkpath(QFileInfo(path).path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return false;
    QLockFile lock(path + ".lock");
    if (!acquire(lock, path) || readMacroLibrary(directory, library) != before)
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
           file.write(bytes) == bytes.size() && file.commit();
}

void discardMacroLibrary(const QString &directory, const QString &library)
{
    const auto path = libraryPath(directory, library);
    if (path.isEmpty() || !QFile::exists(path))
        return;
    QLockFile lock(path + ".lock");
    if (acquire(lock, path) && libraryPath(directory, library) == path)
        QFile::remove(path);
}

bool discardMacroLibrary(const QString &directory, const QString &library, const QJsonObject &expected)
{
    const auto path = libraryPath(directory, library);
    if (path.isEmpty()) return false;
    QLockFile lock(path + ".lock");
    return acquire(lock, path) && readMacroLibrary(directory, library) == expected && QFile::remove(path);
}

bool macroReference(const QJsonObject &value)
{
    return value.size() == 3 && value.value("type") == "macroLink" &&
           macroId(value.value("library").toString()) && macroId(value.value("id").toString());
}

std::optional<MacroCopy> planMacroCopy(const QJsonObject &index, const QString &source,
                                      const QString &targetOwner, QJsonObject &edits,
                                      const std::function<std::optional<QJsonObject>(const QString &)> &read)
{
    const auto origin = macroLibrary(index, source);
    QMap<QString, QString> fields;
    for (auto it = edits.constBegin(); it != edits.constEnd(); ++it) {
        const auto link = it.value().toObject();
        if (link["type"] != "macroLink")
            continue;
        if (link["library"] != origin || !macroReference(link))
            return std::nullopt;
        fields.insert(it.key(), link["id"].toString());
    }
    if (fields.isEmpty())
        return MacroCopy{};
    if (!read || targetOwner.isEmpty() || index.value("variantOf").toObject().contains(targetOwner))
        return std::nullopt;

    // Validate all assignments before rewriting any of them. A variant
    // keeps its links, but a dangling link is still a failed copy.
    const auto entries = read(origin);
    if (!entries || !validMacroLibrary(*entries))
        return std::nullopt;
    for (const auto &id : fields)
        if (!entries->contains(id))
            return std::nullopt;
    if (gameOwner(index, source) == targetOwner)
        return MacroCopy{};

    const auto newId = [] { return QUuid::createUuid().toString(QUuid::WithoutBraces); };
    MacroCopy plan;
    plan.library = macroLibrary(index, targetOwner);
    plan.fresh = plan.library.isEmpty();
    QSet<QString> used;
    if (plan.fresh) {
        // A new game may not be in the index yet. Never replace a broken
        // or multiply owned mapping with a fresh library.
        if (index.value("macroLibraries").toObject().contains(targetOwner))
            return std::nullopt;
        plan.library = newId();
    } else {
        const auto stored = read(plan.library);
        if (!stored || !validMacroLibrary(*stored))
            return std::nullopt;
        plan.before = plan.after = *stored;
        for (const auto &value : *stored)
            used.insert(value.toObject().value("name").toString().toCaseFolded());
    }

    QMap<QString, QString> replacements;
    for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
        const auto &id = it.value();
        if (!replacements.contains(id)) {
            auto data = entries->value(id).toObject();
            const auto name = data.value("name").toString();
            auto candidate = name;
            for (int n = 2; used.contains(candidate.toCaseFolded()); ++n) {
                const auto suffix = " " + QString::number(n);
                auto stem = name.left(64 - suffix.size());
                if (!stem.isEmpty() && stem.back().isHighSurrogate())
                    stem.chop(1);
                candidate = stem.trimmed() + suffix;
            }
            used.insert(candidate.toCaseFolded());
            data.insert("name", candidate);
            replacements.insert(id, newId());
            plan.after.insert(replacements.value(id), data);
        }
        edits.insert(it.key(), QJsonObject{{"type", "macroLink"}, {"library", plan.library},
                                          {"id", replacements.value(id)}});
    }
    return plan;
}

std::optional<QVariantMap> activeAssignments(const QString &directory, const QJsonObject &index,
                                           const QString &profile, const QString &unit,
                                           const QJsonObject &base, const QJsonObject &local, bool mouse)
{
    QVariantMap result;
    QMap<QString, QJsonObject> loaded;
    const auto option = actions::shiftField(mouse);
    const auto key = unit + "/" + option;
    const auto shared = (local.contains(key) ? local : base).value(key);
    if (!shared.isUndefined() && !shared.isBool()) return std::nullopt;
    bool hasSelector = shared.toBool();
    if (hasSelector) result.insert(option, true);
    for (const auto &field : actions::fields(mouse)) {
        // Both field lists visit Primary first. Do not open a linked
        // library for an unreachable layer or for the selector itself.
        if (field.startsWith("layer:")) {
            if (!hasSelector) continue;
            if (mouse) {
                const auto *button = mousebuttons::binding(field);
                if (!mousebuttons::allowsLayer(result.value(button->field, button->fallback), field))
                    continue;
            } else if (result.value("assign:" + field.sliced(6)) == "layer")
                continue;
        }
        const auto key = unit + "/" + field;
        const bool explicitEdit = local.contains(key);
        auto value = (explicitEdit ? local : base).value(key);
        if (value.isUndefined())
            continue;
        if (mouse && mousebuttons::rotation(field) && !actions::reviewable(field, value.toVariant()))
            return std::nullopt;
        const auto reference = value.toObject();
        if (value.isObject() && (reference.value("type") != "macro" || reference.contains("library") ||
                                 reference.contains("id"))) {
            // Resolve after panel locks and inheritance. A shadowed link
            // must never load or invalidate the effective assignment.
            const auto source = explicitEdit ? editOwner(index, profile, key) : QStringLiteral("Defaults");
            const auto library = reference.value("library").toString();
            if (!macroReference(reference) || library != macroLibrary(index, source))
                return std::nullopt;
            if (!loaded.contains(library)) {
                const auto entries = readMacroLibrary(directory, library);
                if (!entries)
                    return std::nullopt;
                loaded.insert(library, *entries);
            }
            value = loaded.value(library).value(reference.value("id").toString());
            if (value.isUndefined())
                return std::nullopt;
        }
        hasSelector |= value == "layer";
        result.insert(field, value.toVariant());
    }
    return result;
}
} // namespace crosspoint
