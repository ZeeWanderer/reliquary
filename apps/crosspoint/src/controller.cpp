#include "controller.h"
#include "session.h"
#include <QByteArrayView>
#include <QCryptographicHash>
#include <QLockFile>
#include <QScopeGuard>
#include <algorithm>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusPendingCallWatcher>
#include <QTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QJsonObject>
#include <QJsonArray>
#include <cerrno>
#include <limits>
#include <optional>
#include <utility>
#include <stop_token>
#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>
import crosspoint.profiles;
import crosspoint.publication;
import crosspoint.gamestate;
import reliquary.jobs;

namespace jobs = reliquary::jobs;

namespace
{
template<class T, class Receiver>
void query(QObject *owner, QDBusMessage request, int deadline, Receiver receive)
{
    request.setAutoStartService(false);
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, deadline), owner);
    QObject::connect(pending, &QDBusPendingCallWatcher::finished, owner, [receive=std::move(receive)](auto *call) {
        const QDBusPendingReply<T> reply = *call;
        call->deleteLater();
        receive(reply);
    });
}

QDBusMessage busQuery(const QString &method, const QString &service)
{
    return QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                           "org.freedesktop.DBus", method) << service;
}

const QString saver = "org.freedesktop.ScreenSaver";
const QString kwin = "org.kde.KWin";
const QString focusScript = "reliquary-crosspoint-focus";
QDBusMessage scripting(const QString &owner, const QString &action)
{
    auto msg = QDBusMessage::createMethodCall(owner, "/Scripting", "org.kde.kwin.Scripting", action);
    msg.setAutoStartService(false);
    return msg;
}

// A rename of profiles.json carries no proof of who wrote it. Keep the
// routing inputs from the last accepted snapshot separate from permissions.
using crosspoint::publication::routingFields;

QString primaryId(const QJsonObject &index, const QString &profile)
{
    return index.value("games").toObject().value(crosspoint::gameOwner(index, profile)).toString();
}

// A directory exchange can replace only an inactive game. Avoid restarting
// active routes by comparing the same sparse layers as output, including
// panels owned by other profiles.
// Keep only fingerprints in the observer. The empty key covers global
// dependencies and fields without a known panel. Their changes invalidate
// every service. A failed read is distinct from a valid empty profile.
QMap<QString, QByteArray> outputDigests(const QString &directory, const QString &profile, const QJsonObject &index)
{
    const auto layers = crosspoint::readProfileLayers(directory, profile, index, {});
    if (!layers) return {};
    QMap<QString, QJsonObject> grouped;
    auto &inputs = grouped[QString{}];
    QSet<QString> panels;
    const auto group = [&](const QJsonObject &edits, const QString &prefix) {
        for (auto it = edits.begin(); it != edits.end(); ++it) {
            const auto panel = crosspoint::panelKey(it.key());
            grouped[panel].insert(prefix + it.key(), it.value());
            if ((panel.endsWith("/assignments") || panel.endsWith("/buttons")) &&
                crosspoint::macroReference(it.value().toObject()))
                panels.insert(panel);
        }
    };
    group(layers->base, "base/");
    group(layers->active, "active/");
    // Resolve reachable links using their actual source after inheritance
    // and locking. A library definition can change without its ID changing.
    for (const auto &panel : std::as_const(panels)) {
        const auto bindings = crosspoint::activeAssignments(directory, index, profile, panel.section('/', 0, 0),
            layers->base, layers->active, panel.endsWith("/buttons"));
        if (!bindings) return {};
        grouped[panel].insert("resolved", QJsonObject::fromVariantMap(*bindings));
    }
    const auto grants = index.value("scriptAccess").toObject().value(profile).toObject();
    if (!grants.isEmpty()) {
        inputs.insert("grants", grants);
        inputs.insert("revision", index.value("scriptRevision"));
        inputs.insert("script", index.value("scriptLinks").toObject().value(profile));
        for (const auto &grant : grants) {
            if (!grant.toObject().contains("macros")) continue;
            const auto library = crosspoint::macroLibrary(index, profile);
            const auto entries = crosspoint::readMacroLibrary(directory, library);
            if (!entries) return {};
            inputs.insert("library", library);
            inputs.insert("entries", *entries);
            break;
        }
    }
    QMap<QString, QByteArray> result;
    for (auto it = grouped.cbegin(); it != grouped.cend(); ++it)
        result.insert(it.key(), QCryptographicHash::hash(QJsonDocument(it.value()).toJson(QJsonDocument::Compact),
                                                        QCryptographicHash::Sha256));
    return result;
}

// The active variant can stay pinned while its application's catalog changes.
// Built-in commands are keyed by game alone. Imports also have a revision.
std::pair<QString, QString> commandSource(const QJsonObject &index, const QString &profile)
{
    const auto id = primaryId(index, profile);
    const auto revision = crosspoint::commandRevision(index, id);
    if (revision.isEmpty() && crosspoint::game::linkKey(id).isEmpty())
        return {};
    return {id, revision};
}

// Several saves can arrive in one notification. Start with surviving
// families, then create any new root before adding its siblings. A later
// default transfer is checked separately, just like an ordinary switch.
bool addProfiles(QJsonObject &index, const QJsonObject &target, const QStringList &added)
{
    QHash<QString, QString> owners;
    for (const auto &name : index.value("games").toObject().keys())
        owners.insert(crosspoint::gameOwner(target, name), crosspoint::gameOwner(index, name));
    for (const auto &name : added) {
        const auto owner = crosspoint::gameOwner(target, name);
        if (!owners.contains(owner)) {
            if (crosspoint::planStoredGame(index, owner, crosspoint::applicationIds(target, owner)))
                return false;
            owners.insert(owner, owner);
        }
        const auto group = owners.value(owner);
        if (name != group && crosspoint::planGame(index, name, {}, {}, -1, group))
            return false;

        // A cross-game copy can create its destination's first library.
        // Never replace a mapping or share an ID with a different game.
        auto libraries = index.value("macroLibraries").toObject();
        if (!libraries.contains(group) && target.value("macroLibraries").toObject().contains(owner)) {
            const auto id = crosspoint::macroLibrary(target, owner);
            if (id.isEmpty())
                return false;
            libraries.insert(group, id);
            index.insert("macroLibraries", libraries);
        }
    }
    return true;
}

bool reconcileProfiles(QJsonObject &before, const QJsonObject &after, QHash<QString, QString> *renames)
{
    const auto oldGames = before.value("games").toObject();
    const auto newGames = after.value("games").toObject();
    QStringList added, removed;
    for (const auto &name : newGames.keys())
        if (!oldGames.contains(name))
            added.append(name);
    for (const auto &name : oldGames.keys())
        if (!newGames.contains(name))
            removed.append(name);
    if (!removed.isEmpty() && added.isEmpty()) {
        // Undo must reproduce the exact prior snapshot by adding a single
        // unreferenced profile. This also works across a resident restart.
        auto replay = after;
        if (removed.size() != 1 || !addProfiles(replay, before, removed) || replay != before)
            return false;
        before = after;
        return true;
    }
    for (const auto &old : removed) {
        // Only the name can change. Match a unique successor by its
        // unchanged application IDs and profile-owned records.
        const auto matches = crosspoint::applicationIds(before, old);
        QStringList candidates;
        for (const auto &name : added) {
            if (matches != crosspoint::applicationIds(after, name))
                continue;
            bool same = true;
            for (const auto *key : {"backupIds", "scriptLinks", "scriptAccess"})
                same &= before.value(key).toObject().value(old) == after.value(key).toObject().value(name);
            if (same)
                candidates.append(name);
        }
        // A renamed application and a newly added sibling have the same
        // IDs. Prefer continuity of the default role, never guess between
        // otherwise indistinguishable siblings.
        if (candidates.size() > 1) {
            const bool root = crosspoint::gameOwner(before, old) == old;
            candidates.removeIf([&](const QString &name) {
                return (name == crosspoint::gameOwner(after, name)) != root;
            });
        }
        if (candidates.size() != 1 || crosspoint::planGame(before, candidates.first(), matches, old))
            return false;
        if (renames)
            renames->insert(old, candidates.first());
        added.removeOne(candidates.first());
    }
    return added.isEmpty() || addProfiles(before, after, added);
}

// A first backup can share a publication with a create, rename or Undo.
// Remove only fresh identities from the comparison copy. Existing IDs must
// still follow their exact profiles through the ordinary rename replay.
bool reconcileBackups(const QJsonObject &before, QJsonObject &after)
{
    const auto prior = before.value("backupIds");
    const auto next = after.value("backupIds");
    if (prior == next)
        return true;
    if ((!prior.isUndefined() && !prior.isObject()) || !next.isObject())
        return false;

    QSet<QString> known, seen;
    for (const auto &entry : prior.toObject()) {
        const auto id = entry.toString();
        if (id.isEmpty() || known.contains(id))
            return false;
        known.insert(id);
    }
    const auto games = after.value("games").toObject();
    auto retained = next.toObject();
    for (const auto &name : retained.keys()) {
        const auto id = retained.value(name).toString();
        if (seen.contains(id))
            return false;
        seen.insert(id);
        if (known.contains(id))
            continue;
        if (!crosspoint::macroId(id) ||
            (name != "Desktop" && name != "Defaults" && !games.value(name).isString()))
            return false;
        retained.remove(name);
    }
    if (retained.size() != known.size())
        return false;
    if (prior.isUndefined())
        after.remove("backupIds");
    else
        after.insert("backupIds", retained);
    return true;
}

bool compatibleRouting(QJsonObject before, QJsonObject after, QHash<QString, QString> *renames = nullptr)
{
    if (!reconcileBackups(before, after))
        return false;
    if (before.value("games") != after.value("games") && !reconcileProfiles(before, after, renames))
        return false;

    // Reproduce a default-role transfer using the same operation as the
    // editor. Even two games with no application IDs must remain distinct.
    before.remove("disabledProfiles");
    before.remove("selectedProfiles");
    if (before.value("variantOf") != after.value("variantOf")) {
        const auto games = before.value("games").toObject();
        const auto members = before.value("variantOf").toObject();
        for (auto it = games.begin(); it != games.end(); ++it) {
            if (members.contains(it.key()))
                continue;
            const auto owner = crosspoint::gameOwner(after, it.key());
            if (owner != it.key() && (members.value(owner) != it.key() ||
                                     !crosspoint::changeVariant(before, owner, "default")))
                return false;
        }
    }
    if (before.value("games").toObject() != after.value("games").toObject())
        return false;
    for (const auto *key : {"profiles", "variantOf", "alternateIds", "paused", "macroLibraries", "backupIds",
                            "scriptLinks", "scriptAccess", "scriptRevision", "commandSets"})
        if (before.value(key) != after.value(key))
            return false;

    const auto pin = after.value("pin");
    if (!pin.isUndefined() && (!pin.isString() || !crosspoint::setPin(before, pin.toString())))
        return false;
    const auto locks = after.value("locks");
    if (!locks.isUndefined() && !locks.isObject())
        return false;
    const auto old = before.value("locks").toObject();
    const auto next = locks.toObject();
    for (const auto &key : old.keys() + next.keys()) {
        if (old.value(key) == next.value(key))
            continue;
        const auto id = key.left(24).toLatin1();
        if (key.indexOf('/') != 24 || QByteArray::fromHex(id).toHex() != id ||
            !crosspoint::routingPanel(key.sliced(25)))
            return false;
        const auto profile = next.value(key);
        if (!profile.isUndefined() && profile != "Desktop" &&
            !before.value("games").toObject().contains(profile.toString()))
            return false;
    }
    return true;
}

// The lease-checked caller reviewed one family's matching, not a wholesale
// preferences reload. Replay only that edit. The rest of the snapshot must
// pass the same checks as an ordinary publication, even if saves coalesced.
bool compatibleMatches(QJsonObject before, const QJsonObject &index, const QString &profile,
                       const QSet<QString> &protectedIds, QHash<QString, QString> &renames)
{
    const auto games = index.value("games").toObject();
    if (!games.value(profile).isString() || !crosspoint::validVariants(index))
        return false;
    const auto owner = crosspoint::gameOwner(index, profile);
    const auto target = routingFields(index);
    // A newly created sibling or a fallback transfer may not have reached
    // the resident yet. All surviving siblings must identify the same game.
    QString source;
    for (const auto &name : before.value("games").toObject().keys()) {
        if (!games.contains(name) || crosspoint::gameOwner(index, name) != owner)
            continue;
        const auto previous = crosspoint::gameOwner(before, name);
        if (!source.isEmpty() && previous != source)
            return false;
        source = previous;
    }
    if (source.isEmpty()) {
        // A new family can start as a manual profile. Require that ordinary
        // creation to be valid before assigning the reviewed IDs.
        auto pending = target;
        if (crosspoint::planMatches(pending, owner, {}, 0, true) ||
            !compatibleRouting(before, routingFields(pending), &renames))
            return false;
        before = pending;
        source = owner;
    }
    const auto oldId = primaryId(before, source);
    const auto newId = primaryId(index, profile);
    if (oldId != newId && (protectedIds.contains(oldId) || protectedIds.contains(newId) ||
                           crosspoint::protectedMatch(index, oldId) || crosspoint::protectedMatch(index, newId)))
        return false;
    const bool pause = index.value("paused").toArray().contains(owner);
    return !crosspoint::planMatches(before, source, crosspoint::applicationIds(index, profile), pause, true) &&
           compatibleRouting(routingFields(before), target, &renames);
}
} // namespace

Controller::Controller(QString dir, QString root, PowerReader power)
    : directory(std::move(dir)), deviceRoot(std::move(root)), readPower(std::move(power))
{
    connect(this, &Controller::changed, this, [this] {
        if (cycleOrigin != active()) cycles.request_stop();
        if (observedProfile != active()) observeProfiles(false);
    });
    connect(this, &Controller::screenAvailable, this, [this](bool unlocked) {
        screenUnlocked = unlocked;
        if (!unlocked && editorWatches.contains("reviewMouse"))
            for (auto &revision : mouseReviews)
                revision = nextMouseReview();
        if (!unlocked) cycles.request_stop();
    });
    connect(this, &Controller::attachmentChanged, this, [this](const QString &unit) {
        mouseReviews.remove(unit);
        ++effectGeneration[unit + "/stage"];
        if (keyboards.contains(unit))
            ++effectGeneration[unit + "/startSampler"];
    });
}
Controller::~Controller()
{
    cycles.request_stop();
    stopTracking();
}

void Controller::Activate(const QString &token, const QString &mode)
{
    if (mode != "tray")
        emit requested(token, mode == "settings" || mode == "profiles" ? mode : QStringLiteral("show"));
}
void Controller::Ready()
{
    if (!calledFromDBus() || editorPid <= 0)
        return;
    const auto caller = message().service();
    query<uint>(this, busQuery("GetConnectionUnixProcessID", caller), 1000,
                [this, caller, expected=editorPid](const auto &pid) {
        if (pid.isError() || pid.value() != expected || expected != editorPid || !editor.isEmpty())
            return;
        cycles.request_stop();
        editor = caller;
        emit attached();
    });
}
void Controller::PreferencesChanged(const QByteArray &receipt)
{
    if (!calledFromDBus() || editor.isEmpty() || editor != message().service()) return;
    const auto next = crosspoint::publication::append(publishingEditor == editor ? pendingPreferences : QJsonObject{}, receipt);
    if (next.isEmpty()) return;
    publishingEditor = editor;
    pendingPreferences = next;
    ++publicationGeneration;
    jobs::cancel(this, "crosspoint.publication");
    readPreferences();
}

void Controller::readPreferences()
{
    const auto read = [this, dir=directory, pending=pendingPreferences, sender=publishingEditor] {
        const auto index = crosspoint::readIndex(dir);
        const bool committed = index && crosspoint::publication::matches(pending, *index);
        return [this, index, pending, sender, committed] {
            if (pendingPreferences != pending || publishingEditor != sender) return;
            // Another save can precede its bus message. Keep the pending
            // scopes for a contiguous successor, but never trust a mismatch.
            if (!committed) {
                if (index) applyPublication(*index, false);
                return;
            }
            pendingPreferences = {};
            const auto data = crosspoint::publication::reviewed(routing, approvedAccess, *index, pending,
                retiringEditor == sender ? retiredAccess : QJsonObject{});
            if (crosspoint::validVariants(data)) applyIndex(data);
            else applyPublication(*index, false);
        };
    };
    if (!asynchronous) return read()();
    if (!jobs::submit(this, "crosspoint.preferences", jobs::Lane::Io, jobs::Priority::Control,
                      [read](std::stop_token) { return read(); }, {.resource="crosspoint.index"}))
        QTimer::singleShot(100, this, [this, pending=pendingPreferences] {
            if (pendingPreferences == pending) readPreferences();
        });
}
void Controller::screenLocked(bool active)
{
    if (screen && !suspending) {
        ++screenGeneration;
        emit screenAvailable(!active);
    }
}

void Controller::checkScreen(std::function<void()> after)
{
    if (suspending)
        return;
    auto bus = QDBusConnection::sessionBus();
    if (!screen) {
        if (!bus.connect(saver, {}, saver, "ActiveChanged", this, SLOT(screenLocked(bool)))) {
            emit screenAvailable(false);
            return;
        }
        screen = new QDBusServiceWatcher(saver, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
        updateSuspendWatch();
        connect(screen, &QDBusServiceWatcher::serviceOwnerChanged, this,
                [this](const QString &, const QString &, const QString &owner) {
                    ++screenGeneration;
                    emit screenAvailable(false);
                    if (!owner.isEmpty())
                        checkScreen();
                });
    }
    // Signal delivery and service replacement invalidate even a successful
    // reply. A stale unlock must never restart an input or capture session.
    const auto generation = screenGeneration;
    if (after) ++pendingChecks;
    query<bool>(screen, QDBusMessage::createMethodCall(saver, "/ScreenSaver", saver, "GetActive"), 500,
                [this, generation, after=std::move(after)](const auto &reply) {
        if (after) --pendingChecks;
        if (generation == screenGeneration) {
            const bool available = !reply.isError() && !reply.value();
            emit screenAvailable(available);
            if (available && after && generation == screenGeneration) after();
        }
        if (after && !needsScreen()) updateScreen();
    });
}

void Controller::PreviewAnimation(const QString &unit, const QString &offer, const QString &run, const QByteArray &data)
{
    if (!calledFromDBus() || editor.isEmpty() || message().service() != editor)
        return;
    if (!data.isEmpty() && (!editorWatches.contains("animationEditor") || !keyboards.contains(unit)))
        return;
    emit animationRequested(unit, offer, run, data);
}

void Controller::Perform(const QString &unit, const QString &action, int value)
{
    if (!calledFromDBus() || editor.isEmpty() || message().service() != editor)
        return;
    if (action == "startSampler" && !keyboards.contains(unit))
        return;
    if (action == "micTest" || action == "headsetInfo" || action == "animationEditor" || action == "reviewMouse") {
        // Device can open over a microphone test. Each surface owns only
        // its own interest in the shared Plasma lock signal.
        const bool wasEmpty = editorWatches.isEmpty();
        if (value)
            editorWatches.insert(action);
        else
            editorWatches.remove(action);
        if (wasEmpty != editorWatches.isEmpty() && (value || !needsScreen()))
            updateScreen();
        return;
    }
    if (action == "stopLow") {
        stopLow(unit);
        return;
    }
    if ((action == "playback" || action == "voice") && value)
        watchPublications();
    if (action == "allowMouse" || action == "stopMouse") {
        ++effectGeneration[unit + "/stage"];
        if (action == "allowMouse") {
            // The editor can still be displaying a previous report. Consume
            // only the offer for the uninterrupted DPI session it reviewed.
            if (!editorWatches.contains("reviewMouse") || !screenUnlocked || suspending ||
                !managedDpi.contains(unit) || value <= 0 || mouseReviews.value(unit) != value)
                return;
            mouseReviews.remove(unit);
            // The granted session inherits the review's lock watch.
            mouseButtons.insert(unit);
        } else {
            mouseButtons.remove(unit);
            updateScreen();
        }
        // Software control can span a profile switch. Only downgrade to
        // plain DPI if the new profile still requests it.
        if (action == "stopMouse" && !managedDpi.contains(unit)) {
            emit outputRequested(unit, false);
            return;
        }
    }
    // A stop revokes only its own pending permission check. An unrelated
    // volume or lighting update must not cancel a voice or text request.
    const auto key = unit + "/" + (action == "stopSampler" ? QString("startSampler") :
                                   action == "stopScript" ? QString("resumeScript") :
                                   action == "stopText" ? QString("startText") : action);
    const auto generation = ++effectGeneration[key];
    const bool trial = action == "stage" && value > 0;
    const auto apply = [this, key, generation, peer=editor, unit, action, value, profile=trial ? active() : QString{}] {
        if (peer != editor || generation != effectGeneration.value(key) || (!profile.isEmpty() && profile != active()))
            return;
        emit effectRequested(unit, action, value);
        if ((action == "startSampler" && !sampling) || (action == "voice" && value && !voiceActive))
            updateScreen();
    };
    if (trial || (action == "voice" && value) ||
        (action == "retryKeyboard" && (keyboards.value(unit) || visualizers.contains(unit))) ||
        action == "startSampler" ||
        action == "resumeScript" || (action == "retryActions" && assignments.contains(unit)) ||
        (action == "startText" && (assignments.contains(unit) || mouseButtons.contains(unit))))
        checkScreen(apply);
    else
        apply();
}

void Controller::Control(const QString &unit, bool enable)
{
    if (calledFromDBus() && !editor.isEmpty() && message().service() == editor) {
        // Retry an existing scoped request only. A stale editor cannot
        // acquire the previous profile's device after a focus switch.
        if (enable && !managedDpi.contains(unit))
            return;
        if (enable)
            watchPublications();
        if (!enable) {
            ++effectGeneration[unit + "/stage"];
            mouseReviews.remove(unit);
            if (mouseButtons.remove(unit))
                updateScreen();
        }
        emit outputRequested(unit, enable);
    }
}
void Controller::ProfileSaved(const QString &name)
{
    if (calledFromDBus() && !editor.isEmpty() && message().service() == editor &&
        (name == "Defaults" || name == active() || std::any_of(locks.constBegin(), locks.constEnd(),
            [&](const auto &owner) { return owner == name; })))
        observeProfiles(true);
}
// The editor is the sole index writer for its lifetime. While it is closed
// the tray can commit a cycle under the same lease, without starting Qt GUI.
void Controller::cycleProfile(const QString &expected)
{
    if (expected == "Desktop" || active() != expected)
        return;
    const auto uncertain = [this, expected] {
        reportCycleFailure(expected, "Could not confirm the change. Check the active profile.");
    };
    if (!editor.isEmpty()) {
        auto call = QDBusMessage::createMethodCall(editor, crosspoint::editorPath,
                                                  crosspoint::editorInterface, "CycleProfile");
        call << expected;
        query<bool>(this, call, 2000, [this, expected, uncertain, target=editor](const auto &reply) {
            if (target != editor) return uncertain();
            if (reply.isError()) return uncertain();
            if (!reply.value()) reportCycleFailure(expected, "The editor declined the change. Check Profiles.");
        });
        return;
    }
    enum class Outcome { Saved, Stale, Busy, Failed };
    if (cycleOrigin != expected || cycles.stop_requested()) {
        cycleOrigin = expected;
        cycles = std::stop_source{};
    }
    // An earlier press can still be queued when focus changes, the session
    // locks or the editor takes ownership. Never redirect it to another game.
    const auto cycle = [dir=directory, expected, previous=routing, ticket=cycles.get_token()] {
        if (ticket.stop_requested()) return Outcome::Stale;
        QLockFile lease(crosspoint::editorLockPath());
        if (!lease.tryLock()) return Outcome::Busy;
        auto index = crosspoint::readIndex(dir);
        if (!index) return Outcome::Failed;
        if (!compatibleRouting(previous, routingFields(*index)) ||
            !crosspoint::cycleVariant(*index, expected) || ticket.stop_requested()) return Outcome::Stale;
        return crosspoint::saveIndex(dir, *index) ? Outcome::Saved : Outcome::Failed;
    };
    const auto receive = [this,expected](Outcome outcome) {
        switch (outcome) {
        case Outcome::Saved: return readPublication(true);
        case Outcome::Stale: return;
        case Outcome::Busy: return reportCycleFailure(expected, "Profiles are busy. Press again when ready.");
        case Outcome::Failed: return reportCycleFailure(expected, "Could not update Profiles. Check the profile files.");
        }
    };
    if (!asynchronous) return receive(cycle());
    if (!jobs::request(this, "crosspoint.cycle", jobs::Lane::Write, jobs::Priority::Control,
                       [cycle](std::stop_token) { return cycle(); }, receive,
                       {.resource="crosspoint.index", .onFailure=uncertain}))
        receive(Outcome::Busy);
}

// Both the profiles/ exchange and an atomic profiles.json save arrive at
// their parent. Until the first save, watch for that parent to appear.
void Controller::watchPublications(bool catchUp)
{
    if (installingWatch || directory.isEmpty() || (publications && !waitingDirectory))
        return;
    if (publications) {
        publications->setEnabled(false);
        publications->deleteLater();
        publications = nullptr;
    }
    auto open = [this, dir=directory, catchUp]() -> jobs::Delivery {
        const int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        std::shared_ptr<int> descriptor;
        QByteArray pending;
        if (fd >= 0) {
            descriptor = std::shared_ptr<int>(new int(fd), [](int *value) { ::close(*value); delete value; });
            const auto path = QFile::encodeName(dir);
            const auto flags = IN_ONLYDIR | IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE | IN_MOVE_SELF;
            if (inotify_add_watch(fd, path.constData(), flags) < 0) {
                const QFileInfo info(dir);
                const int parent = inotify_add_watch(fd, QFile::encodeName(info.absolutePath()).constData(),
                                                     flags | IN_CREATE);
                // Close the race between checking and installing the parent watch.
                if (parent < 0)
                    descriptor.reset();
                else if (inotify_add_watch(fd, path.constData(), flags) < 0)
                    pending = QFile::encodeName(info.fileName());
                else
                    inotify_rm_watch(fd, parent);
            }
        }
        return [this, descriptor, pending, catchUp] {
            installingWatch = false;
            attachWatch(descriptor, pending);
            if (catchUp) {
                // The directory itself may have been removed. Re-read
                // grants even while watching its parent for a replacement.
                readPublication(editor.isEmpty());
                if (descriptor && pending.isEmpty())
                    observeProfiles(true);
            }
        };
    };
    if (!asynchronous)
        return open()();
    // Adding a watch resolves the config directory on its filesystem.
    // Serialize setup with initial load so there is no unobserved gap.
    installingWatch = jobs::submit(this, "crosspoint.watch", jobs::Lane::Io, jobs::Priority::Control,
        [open](std::stop_token) { return open(); }, {.resource="crosspoint.index"});
    if (!installingWatch)
        QTimer::singleShot(100, this, [this, catchUp] { watchPublications(catchUp); });
}

void Controller::attachWatch(std::shared_ptr<int> descriptor, const QByteArray &pending)
{
    if (!descriptor) return;
    waitingDirectory = !pending.isEmpty();
    publications = new QSocketNotifier(*descriptor, QSocketNotifier::Read, this);
    connect(publications, &QSocketNotifier::activated, this, [this, descriptor, pending] {
        const int fd = *descriptor;
        alignas(inotify_event) char events[4096];
        const auto size = ::read(fd, events, sizeof(events));
        if (size < 0 && (errno == EAGAIN || errno == EINTR))
            return;
        bool refresh = false, index = false, lost = size <= 0;
        for (ssize_t offset = 0; offset < size;) {
            const auto *event = reinterpret_cast<const inotify_event *>(events + offset);
            offset += sizeof(inotify_event) + event->len;
            if (event->mask & IN_Q_OVERFLOW) {
                refresh = index = true;
                lost = !pending.isEmpty();
            } else if (!pending.isEmpty()) {
                if (event->len && QByteArrayView(event->name) == pending)
                    lost = true;
            } else if ((event->mask & (IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE)) && event->len) {
                const QByteArrayView name(event->name);
                if (event->mask & IN_ISDIR)
                    refresh |= (event->mask & IN_MOVED_TO) && name == "profiles";
                else
                    index |= name == "profiles.json";
            }
            if (event->mask & (IN_IGNORED | IN_MOVE_SELF))
                lost = true;
        }
        // A pending index event alone must not erase the panel baseline.
        // Recheck all inputs only if a directory exchange actually raced
        // activation. The event stream can span more than one read.
        if (verifyExchange) {
            if (refresh || lost) observedInputs.clear();
            pollfd watcher{fd, POLLIN, 0};
            if (lost || ::poll(&watcher, 1, 0) == 0) verifyExchange = false;
        }
        if (lost) {
            publications->setEnabled(false);
            publications->deleteLater();
            publications = nullptr;
            watchPublications(true);
        }
        if (index && !lost)
            readPublication(editor.isEmpty());
        if (refresh)
            observeProfiles(true);
    });
}

void Controller::refreshProfiles()
{
    observeProfiles(false);
    emit refreshOutput();
}

void Controller::observeProfiles(bool exchange)
{
    // Invalidate unlock replies even if focus returns before the reply.
    if (observedProfile != active()) {
        mouseReviews.clear();
        for (auto it = effectGeneration.begin(); it != effectGeneration.end(); ++it)
            if (it.key().endsWith("/stage") || it.key().endsWith("/startSampler"))
                ++it.value();
    }
    observedProfile = active();
    if (!exchange) observedInputs.clear();
    auto sample = [this, dir=directory, profile=observedProfile, exchange, accepted=approvedIndex()] {
        return [this, exchange, digest=outputDigests(dir, profile, accepted)] {
            const bool refresh = exchange && (digest.isEmpty() || digest != observedInputs);
            QSet<QString> panels;
            if (refresh && !digest.isEmpty() && digest.value(QString{}) == observedInputs.value(QString{})) {
                for (auto it = digest.cbegin(); it != digest.cend(); ++it)
                    if (observedInputs.value(it.key()) != it.value())
                        panels.insert(it.key());
                for (auto it = observedInputs.cbegin(); it != observedInputs.cend(); ++it)
                    if (!digest.contains(it.key()))
                        panels.insert(it.key());
            }
            observedInputs = digest;
            // An activation can race a save before the queued inotify event
            // is consumed. Never credit that save to the earlier activation.
            if (!exchange && publications) {
                pollfd watcher{int(publications->socket()), POLLIN, 0};
                verifyExchange = ::poll(&watcher, 1, 0) != 0;
            }
            if (refresh) emit refreshOutput(panels);
        };
    };
    if (!asynchronous)
        return sample()();
    if (!jobs::submit(this, "crosspoint.output-inputs", jobs::Lane::Io, jobs::Priority::Control,
                      [sample](std::stop_token) { return sample(); }, {.resource="crosspoint.index"})) {
        jobs::cancel(this, "crosspoint.output-inputs");
        observedInputs.clear();
        if (exchange) emit refreshOutput();
    }
}

void Controller::start()
{
    asynchronous = true;
    reload();
}

void Controller::reload()
{
    watchPublications();
    pendingPreferences = {};
    jobs::cancel(this, "crosspoint.preferences");
    ++publicationGeneration;
    jobs::cancel(this, "crosspoint.publication");
    if (!asynchronous) {
        applyIndex(crosspoint::readIndex(directory));
        return;
    }
    if (!jobs::submit(this, "crosspoint.index", jobs::Lane::Io, jobs::Priority::Control,
                      [this, dir=directory](std::stop_token) {
            return [this, data=crosspoint::readIndex(dir)] { applyIndex(data); };
        }, {.resource="crosspoint.index"}))
        QTimer::singleShot(100, this, &Controller::reload);
}

void Controller::readPublication(bool allowRouting)
{
    if (!asynchronous) {
        if (const auto index = crosspoint::readIndex(directory))
            applyPublication(*index, allowRouting);
        return;
    }
    const auto generation = ++publicationGeneration;
    if (!jobs::submit(this, "crosspoint.publication", jobs::Lane::Io, jobs::Priority::Control,
            [this, dir=directory, allowRouting, generation](std::stop_token) {
                return [this, index=crosspoint::readIndex(dir), allowRouting, generation] {
                    if (index && publicationGeneration == generation)
                        applyPublication(*index, allowRouting);
                };
            }, {.resource="crosspoint.index"}))
        QTimer::singleShot(100, this, [this, allowRouting, generation] {
            if (publicationGeneration == generation)
                readPublication(allowRouting);
        });
}

bool Controller::acceptMatches(const QJsonObject &index, const QString &profile)
{
    if (!editor.isEmpty() || profile.isEmpty())
        return false;
    return applyPublication(index, true, profile);
}

auto Controller::beginOutputUpdate()
{
    emit outputUpdate(true);
    return qScopeGuard([this] { emit outputUpdate(false); });
}

bool Controller::applyPublication(const QJsonObject &index, bool allowRouting, const QString &reviewed)
{
    const auto update = beginOutputUpdate();
    const auto before = active();
    const auto link = gameLink();
    const auto previous = locks;
    const auto prior = routing;
    const auto previousScripts = approvedAccess.value("scriptAccess").toObject().value(before);
    const bool wasFollowing = follow;
    const bool wasPinned = activePinned();
    if (!index.value("follow").toBool())
        setFollow(false);
    if (!gameLinks.isEmpty())
        applyGameAccess(index, GrantUpdate::RevokeOnly);
    bool accepted = false;
    if (allowRouting && editor.isEmpty()) {
        const auto next = routingFields(index);
        QHash<QString, QString> renames;
        accepted = reviewed.isEmpty() ? next == routing || compatibleRouting(routing, next, &renames)
                                      : compatibleMatches(routing, index, reviewed, protectedMatches, renames);
        if (accepted && !reviewed.isEmpty()) {
            // Discard a queued file read from before this handoff.
            ++publicationGeneration;
            jobs::cancel(this, "crosspoint.publication");
        }
        if (accepted && next != routing) {
            // Match review may have rewritten IDs during replay. Retain
            // prior access only across a rename with unchanged real IDs.
            // RevokeOnly below still intersects each device and mode.
            for (auto it = renames.cbegin(); it != renames.cend(); ++it) {
                if (crosspoint::applicationIds(routing, it.key()) != crosspoint::applicationIds(next, it.value()))
                    continue;
                if (profileOutputs.contains(it.key()))
                    profileOutputs.insert(it.value(), profileOutputs.take(it.key()));
                crosspoint::renameVariant(approvedAccess, it.key(), it.value());
            }
            approvedAccess.insert("profileOutputs", profileOutputs);
            applyRouting(next);
        }
    }
    if (retiringEditor != editor) {
        retiringEditor = editor;
        retiredAccess = {};
    }
    approvedAccess = crosspoint::publication::restrictAccess(approvedAccess, index,
        editor.isEmpty() ? nullptr : &retiredAccess);
    // Rejecting an incomplete rename still revokes access. Keep the original
    // routing identity for validating a subsequent complete rename. Workers
    // only receive the intersection in approvedIndex().
    const bool revokedScript = (!assignments.isEmpty() || !mouseButtons.isEmpty()) &&
        previousScripts != approvedAccess.value("scriptAccess").toObject().value(before);
    if (wasFollowing != follow || wasPinned != activePinned() || before != active() || link != gameLink())
        emit changed();
    // Resolve once against the accepted routing. The editor may exit
    // between committing a revocation and notifying us. A filesystem
    // publication can revoke access, never issue new grants.
    if (!profileOutputs.isEmpty() || !keyboards.isEmpty() || !gameMode.isEmpty() ||
        !assignments.isEmpty() || !deviceAudio.isEmpty())
        applyKeyboardAccess(index);
    // Switching profiles already dispatches a full hardware refresh.
    if (before == active() && (revokedScript || previous != locks ||
        (accepted && !reviewed.isEmpty() && commandSource(prior, before) != commandSource(routing, before))))
        refreshProfiles();
    return accepted;
}

void Controller::applyIndex(const std::optional<QJsonObject> &data)
{
    const auto update = beginOutputUpdate();
    approvedAccess = crosspoint::publication::access(data.value_or(QJsonObject{}));
    retiredAccess = {};
    const auto before = active();
    const auto commands = commandSource(routing, before);
    gameLinks.clear();
    protectedMatches.clear();
    if (!data) {
        setFollow(false);
        configureAlerts(nullptr);
        pin.clear();
        rules.clear();
        routing = {};
        locks = {};
        emit changed();
        applyKeyboardAccess({});
        return;
    }
    const auto previous = locks;
    configureAlerts(&*data);
    keep = data->value("closeToTray").toBool(true);
    // A file revocation can stop output immediately. It cannot make a
    // registered primary available for reassignment before a trusted load.
    auto applications = data->value("ledGames").toObject().keys();
    for (const auto &source : crosspoint::game::catalog().all())
        applications << source.appId();
    for (const auto &id : applications)
        if (crosspoint::protectedMatch(*data, id))
            protectedMatches.insert(id);
    applyGameAccess(*data, GrantUpdate::Load);
    setFollow(data->value("follow").toBool());
    applyRouting(routingFields(*data));
    emit changed();
    // Resolve the active profile before dispatching the first hardware frame.
    applyKeyboardAccess(*data);
    if (before == active() && (previous != locks || commands != commandSource(routing, before)))
        refreshProfiles();
}

void Controller::applyGameAccess(const QJsonObject &index, GrantUpdate update)
{
    const auto games = index.value("games").toObject();
    const auto access = crosspoint::game::catalog().gameAccess(index);
    // An unsolicited file event may pause the SDK. Only a trusted reload
    // can resume it. Continue checking individual grants while paused.
    sdkPaused = !access.permissions.value("sdk").toBool() || (update == GrantUpdate::RevokeOnly && sdkPaused);
    QHash<QString, QJsonObject> allowed;
    // A grant belongs to the primary application ID, never to a mutable
    // profile name. A pause suspends consumption, not revocation checks.
    for (auto it = games.begin(); it != games.end(); ++it) {
        const auto appId = it.value().toString();
        if (appId.isEmpty())
            continue;
        if (const auto source = access.native.constFind(appId); source != access.native.cend()) {
            if (!source->registration.isEmpty())
                allowed.insert(appId, source->registration);
        } else if (access.permissions.value("enabled").toBool() &&
                   crosspoint::validMatch(appId) && index.value("ledGames").toObject().value(appId).toBool()) {
            allowed.insert(appId, QJsonObject{{"sdk", appId}});
        }
    }
    if (update == GrantUpdate::Load)
        gameLinks = std::move(allowed);
    else
        gameLinks.removeIf([&](auto it) { return allowed.value(it.key()) != it.value(); });
}

void Controller::applyRouting(const QJsonObject &index)
{
    routing = index;
    locks = index.value("locks").toObject();
    const auto games = index.value("games").toObject();
    const auto paused = index.value("paused").toArray();
    pin = index.value("pin").toString();
    if (pin != "Desktop" && (!games.contains(pin) || crosspoint::disabledProfile(index, pin)))
        pin.clear();

    rules = {};
    if (follow) {
        for (auto it = games.begin(); it != games.end(); ++it) {
            if (it.value() == "" || paused.contains(it.key()))
                continue;
            const auto selected = crosspoint::selectedProfile(index, it.key());
            for (const auto &id : crosspoint::applicationIds(index, it.key()))
                rules.insert(id, selected);
        }
    }
}
void Controller::applyKeyboardAccess(const QJsonObject &index)
{
    deviceLights = crosspoint::keyboardSettings({{"keyboards", approvedAccess.value("keyboards")}});
    deviceAudio = crosspoint::keyboardGrants(approvedAccess, "visualizers");
    const auto bindings = crosspoint::keyboardGrants(approvedAccess, "assignments");
    const auto blocks = crosspoint::gameModeSettings(approvedAccess);
    powerPreferences = index.value("keyboardPower").toObject();
    profileOutputs = approvedAccess.value("profileOutputs").toObject();
    resolveOutputs();
    updateAssignments(bindings);
    if (blocks != gameMode) {
        gameMode = blocks;
        emit gameModeChanged(gameMode);
    }
    updateSuspendWatch();
}
void Controller::resolveOutputs()
{
    auto choices = deviceLights;
    QSet<QString> dpi;
    const auto requests = crosspoint::activeOutputPlans(profileOutputs, locks, active());
    for (auto it = requests.begin(); it != requests.end(); ++it) {
        if (it.value() == "dpi")
            dpi.insert(it.key());
        else
            choices.insert(it.key(), choices.value(it.key()) || it.value() == "typing");
    }
    configurePower(powerPreferences, choices);
    // Playback access follows the keyboard, but it may not claim lighting
    // for a different profile just because one profile uses the visualizer.
    auto activeAudio = deviceAudio;
    activeAudio.removeIf([&](const QString &id) { return !choices.contains(id); });
    updateKeyboards(choices, activeAudio);
    // Independent software control owns a longer session than a DPI edit.
    for (const auto &id : managedDpi - dpi) {
        mouseReviews.remove(id);
        if (!mouseButtons.contains(id))
            emit outputRequested(id, false);
    }
    for (const auto &id : dpi - managedDpi)
        emit outputRequested(id, true);
    managedDpi = dpi;
}
void Controller::updateAssignments(const QSet<QString> &next)
{
    if (next == assignments)
        return;
    assignments = next;
    updateScreen();
    emit assignmentsChanged(assignments);
}
void Controller::setSampling(bool active)
{
    if (sampling == active)
        return;
    sampling = active;
    // Perform has already checked the lock before requesting a session.
    // On loss, finish clearing the frame before releasing the lock watch.
    if (!active)
        QMetaObject::invokeMethod(this, &Controller::updateScreen, Qt::QueuedConnection);
}
void Controller::setVoiceActive(bool active)
{
    if (voiceActive == active)
        return;
    voiceActive = active;
    if (!active)
        QMetaObject::invokeMethod(this, &Controller::updateScreen, Qt::QueuedConnection);
}
void Controller::clearEditorWatches()
{
    if (!editorWatches.isEmpty()) {
        editorWatches.clear();
        updateScreen();
    }
}
int Controller::nextMouseReview()
{
    if (lastMouseReview == std::numeric_limits<int>::max())
        lastMouseReview = 0;
    return ++lastMouseReview;
}
void Controller::describeMouseReviews(QVariantMap &report) const
{
    for (auto it = mouseReviews.cbegin(); it != mouseReviews.cend(); ++it)
        report.insert(it.key() + "/mouseReview", it.value());
}
void Controller::observeMice(const QVariantMap &report)
{
    // DPI alone needs a resume signal, even without permission to listen
    // for buttons. Keep that separate from the screen lock subscription.
    QSet<QString> sessions;
    for (auto it = report.cbegin(); it != report.cend(); ++it) {
        if ((it.key().endsWith("/appliedDpi") && it->toInt() > 0) ||
            (it.key().endsWith("/waitingForMouse") && it->toBool()))
            sessions.insert(it.key().section('/', 0, 0));
    }
    if (liveMice != sessions) {
        liveMice = std::move(sessions);
        updateSuspendWatch();
    }

    // A charge update does not invalidate a review. A replacement session
    // needs a fresh reading even when the same device and DPI return.
    mouseReviews.removeIf([&](auto it) { return !liveMice.contains(it.key()); });
    for (const auto &id : std::as_const(liveMice)) {
        if (!report.value(id + "/enabled").toBool() || report.value(id + "/waitingForMouse").toBool() ||
            report.value(id + "/busy").toBool() || report.value(id + "/error").toBool() ||
            report.value(id + "/software").toBool() || mouseButtons.contains(id)) {
            mouseReviews.remove(id);
        } else if (!mouseReviews.contains(id)) {
            mouseReviews.insert(id, nextMouseReview());
        }
    }

    // The first software grant is busy before the HID worker confirms it.
    // A failed start or a lost listener can end control without a Stop request.
    const auto removed = mouseButtons.removeIf([&](const QString &unit) {
        if (report.value(unit + "/software").toBool() || report.value(unit + "/busy").toBool() ||
            report.value(unit + "/waitingForMouse").toBool())
            return false;
        ++effectGeneration[unit + "/stage"];
        if (!managedDpi.contains(unit) && report.value(unit + "/enabled").toBool()) {
            // A lost listener can also downgrade to plain DPI. Wait until
            // observation finishes before changing the output again.
            QMetaObject::invokeMethod(this, [this, unit] {
                if (!managedDpi.contains(unit) && !mouseButtons.contains(unit))
                    emit outputRequested(unit, false);
            }, Qt::QueuedConnection);
        }
        return true;
    });
    if (removed && !needsScreen())
        QMetaObject::invokeMethod(this, &Controller::updateScreen, Qt::QueuedConnection);
}
void Controller::setOutputLockWatch(bool active)
{
    if (outputLockWatch == active)
        return;
    outputLockWatch = active;
    // The output can change synchronously while handling a lock signal.
    // Re-evaluate ownership after that transition has finished.
    QMetaObject::invokeMethod(this, &Controller::updateScreen, Qt::QueuedConnection);
}
bool Controller::needsScreen() const
{
    return outputLockWatch || !editorWatches.isEmpty() || voiceActive || sampling || !keyboards.key(true).isEmpty() ||
           !visualizers.isEmpty() || !assignments.isEmpty() || !mouseButtons.isEmpty();
}
void Controller::updateScreen()
{
    // A voice start can outlive the mic-test grant it replaces. Retain
    // the lock subscription until the last pending action is resolved.
    if (pendingChecks) return;
    if (needsScreen()) {
        checkScreen();
    } else if (screen) {
        QDBusConnection::sessionBus().disconnect(saver, {}, saver, "ActiveChanged", this,
                                                  SLOT(screenLocked(bool)));
        ++screenGeneration;
        screen->deleteLater();
        screen = nullptr;
        updateSuspendWatch();
        emit screenAvailable(false);
    }
}
void Controller::updateKeyboards(const QMap<QString, bool> &next, const QSet<QString> &audio)
{
    if (keyboards != next || visualizers != audio) {
        for (auto it = keyboards.cbegin(); it != keyboards.cend(); ++it)
            if (!next.contains(it.key()))
                ++effectGeneration[it.key() + "/startSampler"];
        keyboards = next;
        visualizers = audio;
        updateScreen();
        emit keyboardsChanged(keyboards, visualizers);
    }
}
QVariantMap Controller::KeyboardStatus(const QString &unit) const
{
    // This is a public session-bus query. Only the matching lighting
    // lease and listener state may leave the owner. No events, names or
    // raw diagnostic strings are part of this interface.
    if (!readOutput)
        return {{"lighting", "starting"}};
    if (!keyboards.contains(unit))
        return {{"lighting", "off"}, {"listening", false}};
    return crosspoint::observedLighting(readOutput(), unit, keyboards.value(unit));
}

QString Controller::active() const
{
    if (!pin.isEmpty())
        return pin;
    if (tracking && !foreground.isEmpty())
        return rules.value(foreground, QStringLiteral("Desktop"));
    return QStringLiteral("Desktop");
}
QJsonObject Controller::approvedIndex() const
{
    const auto granted = [](const QSet<QString> &units) {
        QJsonObject result;
        for (const auto &id : units)
            result.insert(id, true);
        return result;
    };
    auto result = routing;
    const auto scripts = approvedAccess.value("scriptAccess").toObject();
    if (scripts.isEmpty()) result.remove("scriptAccess");
    else result.insert("scriptAccess", scripts);
    result.insert("assignments", granted(assignments));
    result.insert("gameMode", granted(gameMode));
    return result;
}
QJsonObject Controller::gameLink() const
{
    const auto profile = active();
    if (routing.value("paused").toArray().contains(crosspoint::gameOwner(routing, profile)))
        return {};
    const auto id = primaryId(routing, profile);
    const auto link = gameLinks.value(id);
    auto native = link.contains("sdk") ? QJsonObject{} : link;
    if (!tracking || !follow)
        return native;
    // A pin can select a sibling of the automatic variant. Both must
    // resolve to this exact authorized primary game, never an alias.
    if (!sdkPaused && !editorFocused && link.contains("sdk") && foreground == link.value("sdk").toString() &&
        primaryId(routing, rules.value(foreground)) == id)
        return link;
    // Keep an eligible runtime registered before its window appears and
    // across automatic switches to a native feed. Only that feed can paint.
    if (link.contains("sdk") || (pin.isEmpty() && std::any_of(gameLinks.cbegin(), gameLinks.cend(),
            [this](const auto &registration) {
                const auto app = registration.value("sdk").toString();
                return !app.isEmpty() && rules.contains(app);
            })))
        native.insert(sdkPaused ? "sdkPaused" : "sdkStandby", true);
    return native;
}
void Controller::Foreground(const QString &app, const QString &observer, bool inspecting)
{
    if (!calledFromDBus() || !follow || !script)
        return;
    // A previous script can still have a report in flight on this owner.
    if (compositor.isEmpty() || compositor != message().service() ||
        observer != QFileInfo(*script).fileName())
        return;
    const auto id = crosspoint::normalize(app);
    if (tracking && inspecting == editorFocused && foreground == id)
        return;
    const auto before = active();
    const auto previousLink = gameLink();
    const bool first = !tracking;
    tracking = true;
    trackingRetries = 0;
    // Inspection holds a live window's profile, never its SDK grant.
    editorFocused = inspecting;
    foreground = id;
    if (!first && before == active() && previousLink == gameLink())
        return;
    const auto update = beginOutputUpdate();
    emit changed();
    if (before != active() && !profileOutputs.isEmpty())
        resolveOutputs();
}
void Controller::setFollow(bool enabled)
{
    if (follow == enabled)
        return;
    follow = enabled;
    if (!enabled) {
        rules.clear();
        stopTracking();
        delete watcher;
        watcher = nullptr;
        return;
    }
    compositor.clear();
    trackingRetries = 0;
    watcher = new QDBusServiceWatcher(kwin, QDBusConnection::sessionBus(),
                                      QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                const auto update = beginOutputUpdate();
                const auto before = active();
                stopTracking();
                compositor = owner;
                trackingRetries = 0;
                emit changed();
                if (before != active() && !profileOutputs.isEmpty())
                    resolveOutputs();
                if (follow && !owner.isEmpty())
                    startTracking();
            });
    startTracking();
}
void Controller::retryTracking(quint64 attempt)
{
    if (attempt != trackingGeneration || !follow || tracking)
        return;
    stopTracking();
    // At login KWin can own the bus name before /Scripting exists.
    // Unloading an old observer can also take another event loop turn.
    // After a finite startup window wait for the next owner or opt-in.
    static constexpr int delays[] = {150, 350, 750, 1500, 3000, 5000};
    if (trackingRetries == int(std::size(delays)))
        return;
    QTimer::singleShot(delays[trackingRetries++], watcher, [this, generation=trackingGeneration] {
        if (generation == trackingGeneration && follow)
            startTracking();
    });
}
void Controller::startTracking()
{
    if (!follow || script)
        return;
    const auto attempt = ++trackingGeneration;
    if (compositor.isEmpty()) {
        query<QString>(watcher, busQuery("GetNameOwner", kwin), 1000, [this, attempt](const auto &reply) {
            if (attempt != trackingGeneration || !follow)
                return;
            if (reply.isError()) {
                if (reply.error().name() != "org.freedesktop.DBus.Error.NameHasNoOwner")
                    retryTracking(attempt);
                return; // The service watcher handles a missing KWin.
            }
            compositor = reply.value();
            if (!compositor.isEmpty())
                startTracking();
        });
        return;
    }
    // Transient, opt-in observer. Never read titles or install desktop rules.
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;
    script.emplace(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) +
                   "/crosspoint-XXXXXX.js");
    if (!script->open())
        return retryTracking(attempt);
    QByteArray observer = R"JS(
let observed = null;
let held = null;
let last = null;
let inspecting = false;
const editors = @editorIds@;
function report(id, editor) {
    if (id === last && editor === inspecting) return;
    last = id;
    inspecting = editor;
    callDBus("org.reliquary.Crosspoint", "/Crosspoint", "org.reliquary.Crosspoint", "Foreground", id, "@observer@", editor);
}
function application(w) {
    return w ? String(w.desktopFileName || w.resourceClass || "") : "";
}
function watch(w, enable) {
    if (!w) return;
    for (const signal of [w.desktopFileNameChanged, w.windowClassChanged]) {
        if (!signal) continue;
        if (enable) signal.connect(publish);
        else signal.disconnect(publish);
    }
}
function publish() {
    const next = workspace.activeWindow;
    const id = application(next);
    const editor = editors.includes(id.trim().toLowerCase().replace(/\.desktop$/, ""));
    // A game can return to its launcher in the same window behind the
    // editor. Drop the hold without granting focus to the replacement.
    const previous = inspecting ? held : observed;
    const keep = editor && last && previous !== next && application(previous) === last ? previous : null;
    // Move subscriptions even between two windows with the same ID.
    if (observed !== next && observed !== keep) watch(observed, false);
    if (held !== next && held !== keep) watch(held, false);
    if (next !== observed && next !== held) watch(next, true);
    observed = next;
    held = keep;
    report(editor ? (held ? last : "") : id, editor);
}
workspace.windowActivated.connect(publish);
workspace.windowRemoved.connect(function(w) {
    if (w === observed) {
        watch(observed, false);
        observed = null;
    }
    if (w === held) {
        watch(held, false);
        held = null;
        report("", true);
    }
});
publish();
)JS";
    // The generated basename contains only the fixed template and the
    // unique ASCII suffix. No runtime directory is embedded in the script.
    observer.replace("@observer@", QFileInfo(*script).fileName().toLatin1());
    observer.replace("@editorIds@", QJsonDocument(QJsonArray::fromStringList(crosspoint::editorWindowIds()))
                                       .toJson(QJsonDocument::Compact));
    if (script->write(observer) != observer.size() || !script->flush())
        return retryTracking(attempt);
    // An abnormal exit may have left a previous in-memory observer behind.
    bus.asyncCall(scripting(compositor, "unloadScript") << focusScript);
    query<int>(watcher, scripting(compositor, "loadScript") << script->fileName() << focusScript, 1000,
               [this, attempt](const auto &loaded) {
        if (attempt != trackingGeneration || !follow || !script)
            return;
        if (loaded.isError() || loaded.value() < 0)
            return retryTracking(attempt);
        auto run = QDBusMessage::createMethodCall(compositor, "/Scripting/Script" + QString::number(loaded.value()),
                                                  "org.kde.kwin.Script", "run");
        query<void>(watcher, run, 1000, [this, attempt](const auto &reply) {
            if (reply.isError())
                retryTracking(attempt);
        });
        // A successful D-Bus run reply does not guarantee the script
        // executed. Its first report, even an empty desktop, is the proof.
        QTimer::singleShot(1500, watcher, [this, attempt] { retryTracking(attempt); });
    });
}
void Controller::stopTracking()
{
    ++trackingGeneration;
    tracking = false;
    editorFocused = false;
    foreground.clear();
    if (!script)
        return;
    // Queue after load on the same connection, including while it is pending.
    auto bus = QDBusConnection::sessionBus();
    if (script->isOpen() && bus.isConnected())
        bus.send(scripting(compositor, "unloadScript") << focusScript);
    script.reset();
}

void Controller::revealInterruptedEditor(std::function<QString()> takeGrant, std::function<void(bool)> done)
{
    // The bus name is a discovery hint. Only the unique connection of the
    // editor still holding the lease may receive this one-use activation.
    query<QString>(this, busQuery("GetNameOwner", crosspoint::recoveryService), 300,
                   [this, takeGrant, done](const auto &name) {
        if (name.isError() || name.value().isEmpty())
            return done(false);
        const auto peer = name.value();
        query<uint>(this, busQuery("GetConnectionUnixProcessID", peer), 300,
                    [this, peer, takeGrant, done](const auto &pid) {
            qint64 holder = 0;
            QString host, application;
            if (pid.isError() || !QLockFile(crosspoint::editorLockPath()).getLockInfo(&holder, &host, &application)
                || holder != pid.value())
                return done(false);
            auto call = QDBusMessage::createMethodCall(peer, crosspoint::recoveryPath,
                                                       crosspoint::recoveryService, "Reveal");
            query<bool>(this, call << takeGrant(), 500, [done](const auto &reply) {
                done(!reply.isError() && reply.value());
            });
        });
    });
}
