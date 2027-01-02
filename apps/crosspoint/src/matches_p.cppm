module;
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <stdexcept>

module crosspoint.inspection:matches_p;
import :revision_p;
import :lifecycle_p;
import :owner_p;
import crosspoint.profiles;
import crosspoint.gamestate;

namespace crosspoint::inspection
{
namespace
{
bool paused(const QJsonObject &index, const QString &owner)
{
    return index.value("paused").toArray().contains(owner);
}

QJsonObject matchDetails(const QString &directory, const profileOps::Snapshot &state, const QString &profile)
{
    auto summary = profileOps::describe(state, profile);
    const auto primary = applicationIds(state.index, profile).value(0);
    const auto book = commandRevision(state.index, primary);
    const auto native = game::linkKey(primary);
    const auto source = !native.isEmpty() ? native :
                        book.isEmpty() ? "none" : readCommands(directory, book).isEmpty() ? "unavailable" : "imported";
    summary.insert("commands", source);
    summary.insert("protectedPrimary", protectedMatch(state.index, primary));
    return summary;
}

}

QJsonObject editMatches(const QString &directory, const QJsonObject &index, QJsonObject request, bool apply)
{
    using namespace profileOps;
    if (index.value("version") != 2 || index.contains("profiles") || !validRouting(index) ||
        (index.contains("ledGames") && !index.value("ledGames").isObject()))
        throw std::runtime_error("Review the profile index in the editor before changing game matching.");
    const auto profile = request.value("profile").toString();
    const auto games = index.value("games").toObject();
    if (!games.contains(profile))
        throw std::runtime_error("Choose an existing game or variant from list_profiles.");
    const auto owner = gameOwner(index, profile);
    const auto previous = applicationIds(index, profile);
    const auto supplied = request.take("revision");
    const bool undo = request.value("op") == "undo";
    const bool replace = request.contains("ids");
    const auto state = request.value("state").toString();
    if ((!replace && state.isEmpty()) || (undo && (!apply || !replace || state.isEmpty())))
        throw std::runtime_error("Supply the complete application IDs, a pause state or both.");
    if (previous.size() > 128)
        throw std::runtime_error("This game has too many matches for reversible editing. Use the editor.");
    const auto before = snapshot(directory, index);
    const auto revision = before.revision(request);
    if (apply && revision != supplied) staleProfile();
    auto next = before;
    QStringList ids;
    for (const auto &id : request.value("ids").toArray()) {
        if (id.toString().trimmed().isEmpty())
            throw std::runtime_error("Omit empty application IDs. Use an empty array for manual selection.");
        ids.append(id.toString());
    }
    const int pause = state.isEmpty() ? -1 : state == "paused";
    if (pause == 1 && (replace ? ids : previous).isEmpty())
        throw std::runtime_error("A manual profile has no automatic match to pause.");
    checkPlan(planMatches(next.index, profile, replace ? ids : previous, pause, undo || !replace));
    const auto primary = applicationIds(next.index, profile).value(0);
    if (primary != previous.value(0) &&
        (protectedMatch(index, previous.value(0)) || protectedMatch(index, primary)))
        throw std::runtime_error("Disconnect the game or disable its SDK access in the editor before changing its primary ID.");
    if (next.index.value("paused") == QJsonArray{}) next.index.remove("paused");
    if (!validRouting(next.index))
        throw std::runtime_error("The new application matches would leave an invalid game profile.");
    const bool changed = routingState(next.index) != routingState(index);
    QJsonArray profiles, scripts;
    for (const auto &name : games.keys()) {
        if (gameOwner(index, name) != owner) continue;
        profiles.append(name);
        if (!index.value("scriptAccess").toObject().value(name).toObject().isEmpty())
            scripts.append(name);
    }
    QJsonObject result{{"profile", profile}, {"profiles", profiles}, {"profilesWithScriptAccess", scripts},
                       {"before", matchDetails(directory, before, profile)},
                       {"after", matchDetails(directory, next, profile)},
                       {"changed", changed}, {"saved", false}, {"revision", revision}};
    QJsonObject inverse;
    if (changed) {
        auto restored = next.index;
        const auto wasPaused = paused(index, owner);
        if (planMatches(restored, profile, previous, wasPaused, true) || routingState(restored) != routingState(index))
            throw std::runtime_error("Cannot reverse this change safely. Review the profile in the editor.");
        inverse = {{"op", "undo"}, {"profile", profile}, {"ids", QJsonArray::fromStringList(previous)},
                   {"state", wasPaused ? "paused" : "enabled"}};
        inverse.insert("revision", next.revision(inverse));
    }
    if (snapshot(directory, index) != before || readIndex(directory) != index) staleProfile();
    if (!apply || !changed) return result;
    if (!saveIndex(directory, next.index))
        throw std::runtime_error("Cannot save the application matches. Check the profile directory and retry.");
    result.insert("saved", true);
    result.insert("undo", inverse);
    // The file event alone cannot retarget an existing profile. Deliver
    // exactly the reviewed index revision before releasing the writer lease.
    const auto live = sessionRequest({"--session-matches"}, {{"profile", profile}, {"revision", revisionOf(next.index)}});
    result.insert("owner", live.value("owner").toString("unavailable"));
    return result;
}
} // namespace crosspoint::inspection
