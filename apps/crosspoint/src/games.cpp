#include "desk.h"
#include <QHash>
#include <QJsonArray>
#include <QScopeGuard>
#include <utility>
#include <stop_token>
import crosspoint.ledcheck;
import reliquary.jobs;
import crosspoint.profiles;
import crosspoint.gamestate;

QVariantMap Desk::ledGames() const
{
    return state.value("ledGames").toObject().toVariantMap();
}

uint Desk::requestLedCheck(int profile, const QString &expected, const QUrl &folder)
{
    if (sample || loading() || profile <= desktop() || profile >= names.size() ||
        !crosspoint::validMatch(expected) || expected != match(profile) ||
        !crosspoint::game::linkKey(expected).isEmpty() ||
        (!folder.isEmpty() && (!folder.isLocalFile() || !folder.host().isEmpty() || folder.toLocalFile().isEmpty())))
        return 0;
    namespace jobs = reliquary::jobs;
    const auto request = ++ledRequest;
    const bool queued = jobs::submit(this, "crosspoint.ledcheck", jobs::Lane::Io, jobs::Priority::Foreground,
        [this, request, root = steam, expected, path = folder.toLocalFile()](std::stop_token stop) {
            auto result = stop.stop_requested() ? QJsonObject{} : path.isEmpty()
                ? crosspoint::led::inspectSteam(root, expected) : crosspoint::led::inspectPrefix(path);
            return [this, request, report = result.toVariantMap()] {
                if (request == ledRequest) emit ledCheckReady(request, report);
            };
        });
    return queued ? request : 0;
}

void Desk::cancelLedCheck(uint request)
{
    if (request && request == ledRequest) {
        ++ledRequest;
        reliquary::jobs::cancel(this, "crosspoint.ledcheck");
    }
}

bool Desk::setLedGame(int profile, const QString &expected, bool enabled)
{
    if (sample || loading() || linking || profile <= desktop() || profile >= names.size() ||
        !crosspoint::validMatch(expected) || expected != match(profile) ||
        !crosspoint::game::linkKey(expected).isEmpty())
        return false;
    auto next = state;
    crosspoint::setLedAccess(next, expected, enabled);
    if (!save(next))
        return false;
    emit preferencesChanged();
    return true;
}

QString Desk::match(int index) const
{
    return state.value("games").toObject().value(crosspoint::gameOwner(state, names.value(index))).toString();
}
QStringList Desk::matchIds(int index) const
{
    return crosspoint::applicationIds(state, names.value(index));
}
int Desk::matchOwner(const QString &id) const
{
    const auto key = crosspoint::normalize(id);
    if (!key.isEmpty())
        for (int i = desktop() + 1; i < names.size(); ++i)
            if (crosspoint::gameOwner(state, names.at(i)) == names.at(i) && matchIds(i).contains(key))
                return i;
    return -1;
}
bool Desk::paused(int index) const
{
    return state.value("paused").toArray().contains(crosspoint::gameOwner(state, names.value(index)));
}

int Desk::cachedFieldCount(int index) const
{
    // Choosing a profile must never open a file or resolve its locks.
    // Count only its own sparse settings, including hidden overrides.
    if (!cached() || invalid || index < 0 || index >= names.size() || unreadable.contains(names.at(index)))
        return -1;
    return state.value("profiles").toObject().value(names.at(index)).toObject().size();
}

QVariantList Desk::variants() const
{
    // Build a lightweight picker index once per routing edit. Keep individual
    // profile files closed until the editor actually needs their overrides.
    QHash<QString, int> positions, counts;
    for (int i = desktop() + 1; i < names.size(); ++i) {
        positions.insert(names.at(i), i);
        ++counts[crosspoint::gameOwner(state, names.at(i))];
    }
    const auto disabled = state.value("disabledProfiles").toVariant().toStringList();
    const auto pausedGames = state.value("paused").toVariant().toStringList();
    const QSet<QString> off(disabled.begin(), disabled.end()), stopped(pausedGames.begin(), pausedGames.end());
    QVariantList rows{QVariantMap{}, QVariantMap{}};
    for (int i = desktop() + 1; i < names.size(); ++i) {
        const auto &title = names.at(i);
        const auto owner = crosspoint::gameOwner(state, title);
        rows.append(QVariantMap{{"owner", positions.value(owner)},
            {"selected", positions.value(crosspoint::selectedProfile(state, title))},
            {"disabled", off.contains(title)}, {"count", counts.value(owner)},
            {"paused", stopped.contains(owner)}, {"ids", matchIds(i)}});
    }
    return rows;
}

void Desk::gamesChanged()
{
    emit titlesChanged();
    emit preferencesChanged();
    emit routingChanged();
}

bool Desk::cycleProfile(const QString &expected)
{
    auto next = state;
    if (active() != expected || !crosspoint::cycleVariant(next, expected) || !save(next))
        return false;
    gamesChanged();
    return true;
}

bool Desk::setVariant(int index, const QString &action)
{
    if (index <= desktop() || index >= names.size())
        return false;
    auto next = state;
    if (!crosspoint::changeVariant(next, names.at(index), action) || !save(next))
        return false;
    gamesChanged();
    return true;
}

int Desk::addVariant(QString name, int game, int copyFrom)
{
    if (game <= desktop() || game >= names.size() || copyFrom == 0)
        return -1;
    return writeGame(std::move(name), {}, -1, copyFrom, -1, game);
}

int Desk::addGame(QString name, QString id, int editing, int copyFrom, int pause, const QStringList &alternates)
{
    return writeGame(std::move(name), QStringList{id} + alternates, editing, copyFrom, pause, -1);
}

QVariantMap Desk::submitGame(QString name, const QStringList &matches, int editing, int copyFrom, bool paused)
{
    QVariantMap reply;
    const int result = writeGame(std::move(name), matches, editing, copyFrom, paused, -1, nullptr, &reply);
    reply.insert("result", result);
    return reply;
}

int Desk::writeGame(QString name, const QStringList &matches, int editing, int copyFrom, int pause, int group,
                    const QJsonObject *restored, QVariantMap *issue)
{
    name = name.trimmed();
    if (writingScripts || invalid || (editing >= 0 && (editing <= desktop() || editing >= names.size())) ||
        (copyFrom >= 0 && (editing >= 0 || copyFrom >= names.size())))
        return -1;
    const auto old = names.value(editing);
    const bool rename = editing >= 0 && old != name;
    auto next = state;
    crosspoint::MatchIssue rejected;
    if (const int result = crosspoint::planGame(next, name, matches, old, pause, names.value(group), &rejected)) {
        if (issue && rejected.row >= 0) {
            issue->insert("row", rejected.row);
            issue->insert("owner", rejected.owner);
        }
        return result;
    }
    QJsonObject retired;
    if (rename && !cached()) {
        const auto document = crosspoint::overrideDocument(directory, old);
        if (!document) return -4;
        retired = *document;
        if (next.contains("profiles")) {
            auto legacy = next.value("profiles").toObject();
            legacy.remove(old);
            next.insert("profiles", legacy);
        }
    }
    // Prepare the new name before changing the index. Keep the original
    // usable if either write fails. Copies contain only explicit edits.
    std::function<void()> undoCopy, undoFile;
    auto rollback = qScopeGuard([&] {
        if (undoFile) undoFile();
        if (undoCopy) undoCopy();
    });
    if (rename || editing < 0) {
        const auto source = rename ? old : names.value(copyFrom);
        const auto edits = source.isEmpty() ? QVariantMap{} : editsFor(source);
        if (unreadable.contains(source))
            return -4;
        auto json = restored ? *restored : QJsonObject::fromVariantMap(edits);
        if (!rename && !restored && !source.isEmpty() &&
            !copyMacroLinks(source, crosspoint::gameOwner(next, name), next, json, undoCopy))
            return -4;
        if (cached()) {
            auto profiles = next.value("profiles").toObject();
            if (rename)
                profiles.remove(old);
            profiles.insert(name, json);
            next["profiles"] = profiles;
        } else {
            undoFile = crosspoint::stageOverrides(directory, state, name, std::nullopt, json);
            if (!undoFile) return -4;
        }
    }
    if (rename && !cached() && crosspoint::overrideDocument(directory, old) != retired)
        return -4;
    if (!save(next))
        return -4;
    if (!restored && copyFrom >= 0)
        retainCopySource(names.at(copyFrom));
    rollback.dismiss();
    if (editing < 0)
        names.append(name);
    else if (rename) {
        recordProfileMove(old, name);
        names[editing] = name;
        if (!retired.isEmpty() && !crosspoint::discardOverrides(directory, old, retired)) {
            failure = "Rename saved. The old profile was kept. Review its file before reusing the name.";
            emit errorChanged();
        }
        if (sample && foreground == old)
            foreground = name;
    }
    gamesChanged();
    return editing < 0 ? names.size() - 1 : editing;
}

bool Desk::removeGame(int index)
{
    if (writingScripts || index <= desktop() || index >= names.size())
        return false;
    const auto old = names[index];
    const auto owner = crosspoint::gameOwner(state, old);
    if (owner == old && variant(index).value("count").toInt() > 1)
        return false;
    const auto library = old == owner ? crosspoint::macroLibrary(state, old) : QString{};
    QJsonObject retired, entries;
    if (!cached()) {
        const auto document = crosspoint::overrideDocument(directory, old);
        if (!document) return false;
        retired = *document;
        if (!library.isEmpty()) {
            const auto definitions = crosspoint::readMacroLibrary(directory, library);
            if (!definitions) return false;
            entries = *definitions;
        }
    }
    auto next = state;
    if (owner == old)
        crosspoint::setLedAccess(next, match(index), false);
    crosspoint::renameVariant(next, old);
    crosspoint::reassignLocks(next, old);
    for (const auto *key : {"games", "profiles", "alternateIds", "backupIds"}) {
        if (!next.contains(key))
            continue;
        auto values = next.value(key).toObject();
        values.remove(old);
        next[key] = values;
    }
    if (old == owner && paused(index)) {
        auto disabled = next.value("paused").toArray();
        disabled.removeAt(disabled.toVariantList().indexOf(old));
        next["paused"] = disabled;
    }
    if (next.value("last") == old)
        next["last"] = names[desktop()];
    if (next.value("pin") == old)
        next.remove("pin");
    if (!cached() && (crosspoint::overrideDocument(directory, old) != retired ||
                      (!library.isEmpty() && crosspoint::readMacroLibrary(directory, library) != entries)))
        return false;
    if (!save(next))
        return false;
    names.removeAt(index);
    if (cached()) {
        if (!library.isEmpty()) sampleMacros.remove(library);
    } else if ((!retired.isEmpty() && !crosspoint::discardOverrides(directory, old, retired)) ||
               (!library.isEmpty() && !crosspoint::discardMacroLibrary(directory, library, entries))) {
        failure = "Removal saved. An old profile or macro library was kept. Review the files before reusing the name.";
        emit errorChanged();
    }
    unreadable.remove(old);
    if (sample && foreground == old)
        foreground = owner == old ? QString{} : owner;
    gamesChanged();
    return true;
}
QString Desk::pinned() const
{
    return state.value("pin").toString();
}
bool Desk::automatic() const
{
    return state.value("follow").toBool();
}
bool Desk::activePinned() const
{
    return !serviceStopped && (sample || foreground.isEmpty() ? !pinned().isEmpty() : reportedPin);
}
bool Desk::following() const
{
    return !serviceStopped && (sample || foreground.isEmpty() ? automatic() : reportedFollow || tracking);
}
QString Desk::active() const
{
    // A queued pin, rename or removal can fail. Keep displaying the
    // resident's last route until its next report, even during a retry.
    if (serviceStopped)
        return {};
    if (!sample && !foreground.isEmpty())
        return foreground;
    if (names.indexOf(pinned()) >= desktop())
        return pinned();
    const auto index = names.indexOf(foreground);
    if (sample && index > desktop())
        return paused(index) ? names.at(desktop()) : crosspoint::selectedProfile(state, foreground);
    return names[desktop()];
}
bool Desk::pin(const QString &title)
{
    auto next = state;
    if (!crosspoint::setPin(next, title) || !save(next))
        return false;
    emit preferencesChanged();
    emit routingChanged();
    return true;
}
void Desk::simulate(int index)
{
    if (sample && index >= desktop() && index < names.size()) {
        foreground = names[index];
        emit routingChanged();
    }
}
