module;
#include <QJsonArray>
#include <QJsonObject>
#include <QHash>
#include <QStringList>
#include <QVariant>
#include <algorithm>
#include <functional>
#include <optional>
#include <utility>

module crosspoint.profiles;
import crosspoint.assignments;
import crosspoint.gamestate;

namespace crosspoint
{
void setLedAccess(QJsonObject &index, const QString &appId, bool enabled)
{
    auto grants = index.value("ledGames").toObject();
    if (enabled)
        grants.insert(appId, true);
    else
        grants.remove(appId);
    if (grants.isEmpty())
        index.remove("ledGames");
    else
        index.insert("ledGames", grants);
}

bool protectedMatch(const QJsonObject &index, const QString &primary)
{
    if (primary.isEmpty())
        return false;
    const auto key = game::linkKey(primary);
    // An incomplete registration still belongs to its original game.
    return index.value("ledGames").toObject().value(primary).toBool() ||
           (!key.isEmpty() && index.contains(key));
}

// Never let an orphaned permission, lock or identity attach to a new name.
bool reservedProfileName(const QJsonObject &index, const QString &name)
{
    for (const auto *key : {"scriptLinks", "scriptAccess", "backupIds", "macroLibraries", "alternateIds", "profileOutputs"})
        if (index.value(key).toObject().contains(name))
            return true;
    for (const auto &owner : index.value("locks").toObject())
        if (owner == name)
            return true;
    return index.value("last") == name || index.value("pin") == name || index.value("paused").toArray().contains(name);
}

namespace
{
int plan(QJsonObject &index, const QString &name, const QStringList &matches,
         const QString &editing, int pause, const QString &group, bool stored, MatchIssue *issue = nullptr)
{
    if (issue)
        *issue = {};
    auto games = index.value("games").toObject();
    const bool edit = !editing.isEmpty();
    if (name.isEmpty() || name != name.trimmed() || name.size() > 80 || !name.isValidUtf16() || name.contains(QChar::Null) ||
        name.compare(QStringLiteral("Defaults"), Qt::CaseInsensitive) == 0 ||
        name.compare(QStringLiteral("Desktop"), Qt::CaseInsensitive) == 0 ||
        (name != editing && reservedProfileName(index, name)) ||
        (edit && !games.contains(editing)) ||
        (!group.isEmpty() && (edit || !matches.isEmpty() || !games.contains(group))))
        return -1;
    const auto previous = gameOwner(index, editing);
    QHash<QString, QString> occupied;
    for (auto it = games.constBegin(); it != games.constEnd(); ++it) {
        if (it.key() != editing && it.key().compare(name, Qt::CaseInsensitive) == 0)
            return -1;
        if (matches.isEmpty() || it.key() == previous || gameOwner(index, it.key()) != it.key())
            continue;
        for (const auto &id : applicationIds(index, it.key()))
            occupied.insert(id, it.key());
    }

    if (!group.isEmpty()) {
        auto members = index.value("variantOf").toObject();
        members.insert(name, gameOwner(index, group));
        games.insert(name, "");
        index.insert("games", games);
        index.insert("variantOf", members);
        return 0;
    }

    // A picker reuses stored IDs even when another row is changed. Never
    // strip a second Steam prefix or .desktop suffix from a retained ID.
    const auto previousIds = edit ? applicationIds(index, editing) : QStringList{};
    QStringList ids;
    bool feed = false;
    for (int row = 0; row < matches.size(); ++row) {
        const auto &raw = matches.at(row);
        if (!stored && raw.trimmed().isEmpty())
            continue;
        const auto reject = [&](int code, const QString &owner = {}) {
            if (issue)
                *issue = {row, owner};
            return code;
        };
        const auto key = stored || previousIds.contains(raw) ? raw : normalize(raw);
        if (!validMatch(key))
            return reject(-2);
        // Allow exact replay and unrelated edits to old profiles. A new
        // match must be a window that can actually trigger switching.
        if (!stored && !previousIds.contains(key) && editorWindowIds().contains(key))
            return reject(-7);
        if (ids.contains(key))
            return reject(-5);
        if (const auto it = occupied.constFind(key); it != occupied.cend())
            return reject(-3, it.value());
        // Both game commands and telemetry are selected by the primary ID.
        if (!game::linkKey(key).isEmpty()) {
            if (feed || (stored && !ids.isEmpty())) return reject(-6);
            feed = true;
            ids.prepend(key);
        } else {
            ids.append(key);
        }
    }

    const auto id = ids.isEmpty() ? QString{} : ids.takeFirst();
    const auto owner = edit && editing != previous ? previous : name;
    if (edit && games.value(previous) != id)
        setLedAccess(index, games.value(previous).toString(), false);
    if (edit && editing != name) {
        games.remove(editing);
        renameVariant(index, editing, name);
        auto identities = index.value("backupIds").toObject();
        if (identities.contains(editing)) {
            identities.insert(name, identities.take(editing));
            index.insert("backupIds", identities);
        }
        reassignLocks(index, editing, name);
        for (auto key : {"pin", "last"})
            if (index.value(key) == editing)
                index[key] = name;
    }
    if (edit) {
        auto paused = index.value("paused").toArray();
        qsizetype pos = 0;
        while (pos < paused.size() && paused.at(pos) != previous) ++pos;
        const bool wasPaused = pos < paused.size();
        const bool stop = !id.isEmpty() && (pause < 0 ? wasPaused : pause != 0);
        if (wasPaused && stop)
            paused.replace(pos, owner);
        else if (wasPaused)
            paused.removeAt(pos);
        else if (stop)
            paused.append(owner);
        if (index.contains("paused") || !paused.isEmpty())
            index.insert("paused", paused);
    }
    games.insert(name, "");
    games.insert(owner, id);
    index.insert("games", games);
    auto aliases = index.value("alternateIds").toObject();
    if (edit)
        aliases.remove(previous);
    if (!ids.isEmpty())
        aliases.insert(owner, QJsonArray::fromStringList(ids));
    if (aliases.isEmpty())
        index.remove("alternateIds");
    else
        index.insert("alternateIds", aliases);
    return 0;
}
} // namespace

int planGame(QJsonObject &index, const QString &name, const QStringList &matches,
             const QString &editing, int pause, const QString &group, MatchIssue *issue)
{
    return plan(index, name, matches, editing, pause, group, false, issue);
}

int planMatches(QJsonObject &index, const QString &profile, const QStringList &matches, int pause, bool stored)
{
    if (pause < -1 || pause > 1 || !index.value("games").toObject().value(profile).isString())
        return -1;
    // In the picker the pause toggle is disabled when the last ID is
    // cleared. Here an explicit pause is a request that must be honored.
    if (pause == 1 && std::ranges::all_of(matches, [](const QString &id) { return id.trimmed().isEmpty(); }))
        return -2;
    const auto owner = gameOwner(index, profile);
    return plan(index, owner, matches, owner, pause, {}, stored);
}

int planStoredGame(QJsonObject &index, const QString &name, const QStringList &normalized)
{
    return plan(index, name, normalized, {}, -1, {}, true);
}

CyclePlan planCycle(const QJsonObject &index, const QString &profile, const QString &key, const ProfileReader &read)
{
    const auto reject = [](const QString &error) {
        CyclePlan plan;
        plan.error = error;
        return plan;
    };
    const auto field = key.section('/', 1);
    if (profile == "Defaults" || profile == "Desktop" || !index.value("games").toObject().value(profile).isString() ||
        !validVariants(index) || key.indexOf('/') < 1 || !actions::valid(field, "profileCycle"))
        return reject("Choose a game with at least two enabled profiles under Variants.");
    const auto unit = key.section('/', 0, 0) + "/";
    const auto panel = panelFor(field);
    if (index.value("locks").toObject().contains(unit + panel))
        return reject("Unlock this panel before assigning Profile Cycle across a game.");
    const auto base = read("Defaults");
    if (!base)
        return reject("Repair Defaults before changing assignments.");

    CyclePlan plan;
    plan.game = gameOwner(index, profile);
    plan.members.append(plan.game);
    const auto variants = index.value("variantOf").toObject();
    for (auto it = variants.begin(); it != variants.end(); ++it)
        if (it.value() == plan.game)
            plan.members.append(it.key());

    const bool mouse = panel == "buttons";
    const bool shifted = field.startsWith("layer:");
    const auto primary = (mouse ? QString{} : QStringLiteral("assign:")) + field.section(':', -1);
    for (const auto &name : std::as_const(plan.members)) {
        const auto edits = read(name);
        if (!edits)
            return reject("Cannot read " + name + ". Reopen the editor after repair.");
        plan.enabled += !disabledProfile(index, name);
        // Inheriting Profile Cycle still requires an explicit local binding.
        plan.changed += edits->value(key) != "profileCycle";
        const auto effective = [&](const QString &slot) {
            const auto path = unit + slot;
            return edits->contains(path) ? edits->value(path) : base->value(path);
        };
        const auto ordinary = effective(primary).toString(actions::fallback(primary));
        if (effective(field) == "layer" || (shifted && ordinary == "layer"))
            plan.error = "This slot holds G-Shift in " + name + ". Choose another control.";
        if (!shifted || !plan.error.isEmpty())
            continue;
        if (mouse && ordinary == "native")
            plan.error = "Choose a primary software action instead of Pass through in " + name + ".";
        else if (!effective(actions::shiftField(mouse)).toBool() &&
                 std::ranges::none_of(actions::fields(mouse), [&](const QString &slot) {
                     return !slot.startsWith("layer:") && effective(slot) == "layer";
                 }))
            plan.error = "Assign a G-Shift key in " + name + " or allow G-Shift from other devices.";
    }
    if (plan.error.isEmpty() && plan.enabled < 2)
        plan.error = "Add or enable a second profile under Variants to cycle through this game.";
    if (plan.error.isEmpty() && !plan.changed)
        plan.error = "All profiles already use Profile Cycle on this control.";
    return plan;
}
} // namespace crosspoint
