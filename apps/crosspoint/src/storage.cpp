#include "desk.h"
#include "scriptstudio.h"
#include "session.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QScopeGuard>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <stop_token>
import crosspoint.devices;
import crosspoint.gamestate;
import crosspoint.animations;
import crosspoint.profiles;
import crosspoint.support;
import crosspoint.publication;
import crosspoint.scripts;
import crosspoint.assignments;
import crosspoint.shortcuts;
import crosspoint.login;
import reliquary.jobs;
import reliquary.steamgames;

namespace jobs = reliquary::jobs;

namespace
{
std::optional<crosspoint::Preset> presetKind(const QString &family)
{
    if (family == "macro")
        return crosspoint::Preset::Macro;
    if (family == "gameMode")
        return crosspoint::Preset::GameMode;
    if (family == "keys")
        return crosspoint::Preset::KeySet;
    if (family == "eq")
        return crosspoint::Preset::Equalizer;
    if (family == "voice")
        return crosspoint::Preset::Voice;
    if (family == "voiceEffects")
        return crosspoint::Preset::VoiceEffects;
    if (family == "animation")
        return crosspoint::Preset::Animation;
    if (family == "dpi")
        return crosspoint::Preset::Sensitivity;
    return std::nullopt;
}
}

bool Desk::openPresets(const QString &family)
{
    const auto kind = presetKind(family);
    if (!kind)
        return false;
    if (storage) {
        if (collections.contains(family)) return true;
        requestCollection(family);
        return false;
    }
    if (sample) {
        if (!collections.contains(family))
            collections.insert(family, {});
        return true;
    }
    auto stored = crosspoint::readPresets(directory, *kind);
    if (!stored) {
        collections.remove(family);
        return false;
    }
    collections.insert(family, *stored);
    return true;
}

QVariantMap Desk::presets(const QString &family) const
{
    return collections.value(family).toVariantMap();
}

bool Desk::editPreset(const QString &family, const QString &from, QString to, const QVariantMap &fields)
{
    const auto kind = presetKind(family);
    auto collection = collections.find(family);
    if (!settingsReady() || !kind || collection == collections.end())
        return false;
    const auto definition = QJsonObject::fromVariantMap(fields);
    if (*kind == crosspoint::Preset::Macro && !validMacroTargets(definition))
        return false;
    const auto next = crosspoint::editPreset(*kind, *collection, from, to.trimmed(), definition);
    if (!next || (!cached() && !crosspoint::savePresets(directory, *kind, *collection, *next)))
        return false;
    *collection = *next;
    stage();
    return true;
}

QString Desk::duplicatePreset(const QString &family, const QString &source, QString name, bool builtIn)
{
    const auto collection = collections.constFind(family);
    if (collection == collections.cend() || (builtIn && family != "animation"))
        return {};
    const auto fields = builtIn ? crosspoint::animations::create(source) : collection->value(source).toObject();
    if (fields.isEmpty())
        return {};
    if (name.isEmpty()) {
        QSet<QString> taken;
        for (auto it = collection->begin(); it != collection->end(); ++it)
            taken.insert(it.key().toCaseFolded());
        const auto stem = source.startsWith("Copy of ") ? source : "Copy of " + source;
        for (int i = 1; ; ++i) {
            const auto suffix = i == 1 ? QString{} : " " + QString::number(i);
            name = stem.left(64 - suffix.size());
            if (name.back().isHighSurrogate())
                name.chop(1);
            name = name.trimmed() + suffix;
            if (!taken.contains(name.toCaseFolded()))
                break;
        }
    }
    return editPreset(family, {}, name, fields.toVariantMap()) ? name.trimmed() : QString{};
}


// Only value snapshots cross the editor boundary. At most one snapshot is
// being committed. Rapid gestures edit the next projection in place.
struct Desk::Storage {
    struct Snapshot {
        QJsonObject state, shortcuts;
        QMap<QString,QJsonObject> presets, libraries;
        std::optional<BackupChange> backup;
        explicit Snapshot(const Desk &view)
            : state(view.state), shortcuts(view.sampleShortcuts), presets(view.collections),
              libraries(view.sampleMacros), backup(view.pendingBackup) {}
        Snapshot() = default;
        QJsonObject index() const {
            auto result = state;
            result.remove("profiles");
            result.insert("version", 2);
            if (!result.contains("games"))
                result.insert("games", QJsonObject{});
            return result;
        }
        bool write(const QString &dir, const Snapshot &before, const QSet<QString> &copies,
                   bool &cleanupPending) const;
    };
    Snapshot committed;
    int closeResult = 0;
    QJsonArray moves;
    bool loading = true, dirty = false, writing = false, failed = false;
    QSet<QString> fetchingPresets;
    QSet<QString> notify, published, copySources;
};

const QJsonObject &Desk::committedIndex() const
{
    return storage ? storage->committed.state : state;
}

void Desk::requestCollection(const QString &family)
{
    // Only macro presets participate in shortcut reference validation. The
    // remaining collections have no dependencies until their picker opens.
    // Closing and reopening a picker must never queue a second read that
    // could later overwrite the first edit and its compare-before-write base.
    if (storage->fetchingPresets.contains(family)) return;
    storage->fetchingPresets.insert(family);
    const auto failed = [this, family] {
        storage->fetchingPresets.remove(family);
        emit collectionReady(family, false);
    };
    if (!jobs::submit(this, "crosspoint.presets." + family, jobs::Lane::Io, jobs::Priority::Visible,
        [this, dir=directory, family](std::stop_token) {
            auto items = crosspoint::readPresets(dir, *presetKind(family));
            return [this, family, items=std::move(items)] {
                storage->fetchingPresets.remove(family);
                if (items) {
                    collections[family] = *items;
                    storage->committed.presets[family] = *items;
                }
                emit collectionReady(family, bool(items));
            };
        }, {.resource="crosspoint.files", .onFailure=failed}))
        QTimer::singleShot(0, this, failed);
}

bool Desk::Storage::Snapshot::write(const QString &dir, const Snapshot &before, const QSet<QString> &copies,
                                    bool &cleanupPending) const
{
    // Only the editor holds the writer lease. Keep external changes visible
    // and restore our own writes on failure, without undoing a later edit.
    const auto disk = crosspoint::readIndex(dir);
    if (!disk) return false;
    Snapshot original;
    original.state = *disk;
    if (original.index() != before.index()) return false;
    const auto old = before.state.value("profiles").toObject();
    const auto now = state.value("profiles").toObject();
    // Hold the complete document through publication, including any receipt.
    // A missing file is valid for a profile with no overrides.
    QMap<QString, QJsonObject> retiredProfiles, retiredLibraries;
    QSet<QString> copiedLibraries;
    const bool libraryEdit = before.libraries != libraries || before.shortcuts != shortcuts;
    for (auto it = old.begin(); it != old.end(); ++it) {
        // A copy reads its source without changing it. Check both the
        // source fields and the library used to resolve any linked macros.
        const bool copied = copies.contains(it.key());
        if (!copied && !libraryEdit && now.value(it.key()) == it.value()) continue;
        if (!now.contains(it.key())) {
            const auto document = crosspoint::overrideDocument(dir, it.key());
            if (!document) return false;
            retiredProfiles.insert(it.key(), *document);
        }
        const auto fields = it.value().toObject();
        if (crosspoint::readOverrides(dir, it.key(), *disk) != fields) return false;
    }
    for (const auto &name : copies) {
        // Edits and a copy can be coalesced into the same file job.
        for (const auto &fields : {old.value(name).toObject(), now.value(name).toObject()})
            for (const auto &field : fields)
                if (const auto link = field.toObject(); crosspoint::macroReference(link))
                    copiedLibraries.insert(link.value("library").toString());
    }
    for (const auto &id : std::as_const(copiedLibraries)) {
        if (before.libraries.contains(id)) {
            if (crosspoint::readMacroLibrary(dir, id) != before.libraries.value(id)) return false;
        } else if (!libraries.contains(id)) return false;
    }
    for (auto it = before.libraries.cbegin(); it != before.libraries.cend(); ++it) {
        if (libraries.contains(it.key())) continue;
        if (crosspoint::readMacroLibrary(dir, it.key()) != *it) return false;
        retiredLibraries.insert(it.key(), *it);
    }
    for (auto it = shortcuts.begin(); it != shortcuts.end(); ++it)
        if (before.shortcuts.value(it.key()) != it.value() &&
            !crosspoint::shortcuts::validate(it.value().toObject(), true).isEmpty()) return false;
    QList<std::function<void()>> undo;
    auto rollback = qScopeGuard([&] {
        for (auto it = undo.crbegin(); it != undo.crend(); ++it) (*it)();
    });
    if (backup) {
        const auto &[action, id, bytes] = *backup;
        if (action == BackupChange::Create) {
            if (!crosspoint::saveBackup(dir, id, bytes)) return false;
            undo.append([&] { crosspoint::discardBackup(dir, backup->id, backup->bytes); });
        } else if (action == BackupChange::Check && crosspoint::readBackup(dir, id) != bytes) {
            return false;
        }
    }
    for (auto it = presets.cbegin(); it != presets.cend(); ++it) {
        const auto source = before.presets.value(it.key()), dest = it.value();
        if (source == dest) continue;
        const auto kind = *presetKind(it.key());
        if (!crosspoint::savePresets(dir, kind, source, dest)) return false;
        undo.append([&, kind, source, dest] { crosspoint::savePresets(dir, kind, dest, source); });
    }
    // New definitions must precede their bindings, while deletions must
    // follow the reset of every affected control.
    const auto definitions = [&](bool removing) {
        for (auto it = libraries.cbegin(); it != libraries.cend(); ++it) {
            const auto key = it.key();
            const auto source = before.libraries.value(key), dest = it.value();
            if (source == dest || (source.size() > dest.size()) != removing) continue;
            if (!crosspoint::saveMacroLibrary(dir, key, source, dest)) return false;
            undo.append([&, key, source, dest] {
                if (before.libraries.contains(key))
                    crosspoint::saveMacroLibrary(dir, key, dest, source);
                else
                    crosspoint::discardMacroLibrary(dir, key, dest);
            });
        }
        if (before.shortcuts != shortcuts && (before.shortcuts.size() > shortcuts.size()) == removing) {
            if (!crosspoint::shortcuts::save(dir, before.shortcuts, shortcuts)) return false;
            undo.append([&] { crosspoint::shortcuts::save(dir, shortcuts, before.shortcuts); });
        }
        return true;
    };
    if (!definitions(false)) return false;
    for (auto it = now.begin(); it != now.end(); ++it) {
        const auto name = it.key();
        if (old.value(name) == it.value()) continue;
        std::optional<QJsonObject> previous;
        if (old.contains(name)) previous = old.value(name).toObject();
        auto revert = crosspoint::stageOverrides(dir, *disk, name, previous, it.value().toObject());
        if (!revert) return false;
        undo.append(std::move(revert));
    }
    if (!definitions(true)) return false;
    if (backup && backup->action == BackupChange::Remove) {
        if (!crosspoint::discardBackup(dir, backup->id, backup->bytes)) return false;
        undo.append([&] { crosspoint::saveBackup(dir, backup->id, backup->bytes); });
    }
    if (before.index() != index()) {
        if (crosspoint::readIndex(dir) != disk) return false;
        // Staging the destination and its definitions can take time. An
        // outside edit to a source never changes the index we just checked.
        // Compare against our staged values if this job also edited them.
        for (const auto &name : copies) {
            if (now.contains(name) &&
                crosspoint::readOverrides(dir, name, *disk) != now.value(name).toObject())
                return false;
        }
        for (const auto &id : std::as_const(copiedLibraries))
            if (libraries.contains(id) && crosspoint::readMacroLibrary(dir, id) != libraries.value(id))
                return false;
        for (auto it = retiredProfiles.cbegin(); it != retiredProfiles.cend(); ++it)
            if (crosspoint::overrideDocument(dir, it.key()) != *it) return false;
        for (auto it = retiredLibraries.cbegin(); it != retiredLibraries.cend(); ++it)
            if (crosspoint::readMacroLibrary(dir, it.key()) != *it) return false;
        auto changed = index();
        if (disk->contains("profiles")) {
            auto legacy = disk->value("profiles").toObject();
            for (auto it = retiredProfiles.cbegin(); it != retiredProfiles.cend(); ++it)
                legacy.remove(it.key());
            changed["profiles"] = legacy;
        }
        if (!crosspoint::saveIndex(dir, changed)) return false;
    }
    rollback.dismiss();
    // The index is committed. Preserve a late edit and its definitions
    // without retrying the entire transaction against a stale index.
    for (auto it = retiredProfiles.cbegin(); it != retiredProfiles.cend(); ++it)
        if (!it->isEmpty() && !crosspoint::discardOverrides(dir, it.key(), *it))
            cleanupPending = true;
    if (!cleanupPending)
        for (auto it = retiredLibraries.cbegin(); it != retiredLibraries.cend(); ++it)
            if (!crosspoint::discardMacroLibrary(dir, it.key(), *it))
                cleanupPending = true;
    return true;
}

bool Desk::loading() const { return storage && storage->loading; }
int Desk::closeResult() const { return storage ? storage->closeResult : 0; }
bool Desk::saving() const { return loginWriting || editingLibrary || linking || writingScripts || (storage && (storage->writing || storage->dirty)); }
bool Desk::saveFailed() const { return storage && storage->failed; }

QString Desk::error() const
{
    // An accepted edit clears validation errors, but the entire draft still
    // needs a successful retry before it can reach the tray.
    if (failure.isEmpty() && saveFailed())
        return "Unsaved changes. Check storage or edits made outside Crosspoint.";
    return failure;
}

std::optional<QJsonObject> Desk::readProfile(const QString &name) const
{
    if (!cached()) return crosspoint::readOverrides(directory, name, state);
    if (unreadable.contains(name)) return {};
    return state.value("profiles").toObject().value(name).toObject();
}

void Desk::startStorage()
{
    storage = std::make_shared<Storage>();
    invalid = true;
    struct Initial {
        std::optional<QJsonObject> index, shortcuts;
        QJsonObject profiles;
        QMap<QString,QJsonObject> libraries, presets, books;
        QSet<QString> missing, broken;
    };
    const auto data = std::make_shared<Initial>();
    const auto dir = directory;
    if (!jobs::submitGraph(this, "crosspoint.profiles", jobs::Priority::Visible, {
        {"index", jobs::Lane::Io, {}, [dir,data](std::stop_token) -> jobs::Delivery {
            data->index = crosspoint::readIndex(dir);
            return {};
        }},
        {"overrides", jobs::Lane::Io, {0}, [dir,data](std::stop_token token) -> jobs::Delivery {
            if (!data->index) return {};
            const auto &index = *data->index;
            QStringList names{"Defaults", "Desktop"};
            names.append(index.value("games").toObject().keys());
            // Sets belong to an application ID and survive removal of its last variant.
            for (const auto &appId : index.value("commandSets").toObject().keys()) {
                if (token.stop_requested()) break;
                const auto revision = crosspoint::commandRevision(index, appId);
                if (!revision.isEmpty() && !data->books.contains(revision))
                    data->books.insert(revision, crosspoint::readCommands(dir, revision));
            }
            for (const auto &name : std::as_const(names)) {
                if (token.stop_requested()) break;
                const auto edits = crosspoint::readOverrides(dir, name, index);
                if (edits) data->profiles.insert(name, *edits);
                else data->broken.insert(name);
                const auto library = crosspoint::macroLibrary(index, name);
                if (library.isEmpty() || data->libraries.contains(library)) continue;
                const auto entries = crosspoint::readMacroLibrary(dir, library);
                if (entries) data->libraries.insert(library, *entries);
                else data->missing.insert(library);
            }
            return {};
        }},
        {"bindings", jobs::Lane::Io, {}, [dir,data](std::stop_token) -> jobs::Delivery {
            if (auto items = crosspoint::readPresets(dir, crosspoint::Preset::Macro))
                data->presets.insert("macro", *items);
            data->shortcuts = crosspoint::shortcuts::read(dir);
            return {};
        }},
        {"publish", jobs::Lane::Cpu, {1,2}, [this,data](std::stop_token) {
            return [this,data] {
                invalid = !data->index;
                if (invalid) {
                    failure = "Cannot read profiles.json. Saving is disabled.";
                    emit errorChanged();
                } else {
                    state = *data->index;
                    state.insert("profiles", data->profiles);
                    names.append(state.value("games").toObject().keys());
                    collections = data->presets;
                    commandBooks = data->books;
                    unreadable = data->broken;
                    missingLibraries = data->missing;
                    sampleMacros = data->libraries;
                    shortcutsMissing = !data->shortcuts;
                    sampleShortcuts = data->shortcuts.value_or(QJsonObject{});
                }
                storage->committed = Storage::Snapshot(*this);
                emit preferencesChanged();
                storage->loading = false;
                emit titlesChanged();
                emit routingChanged();
                emit paletteChanged();
                emit swatchesChanged();
                emit guidesChanged();
                emit storageReady();
                emit storageChanged();
                projectDevices();
            };
        }}
    }, {.onFailure=[this] {
        storage->loading = false;
        failure = "Could not load profiles. Saving is disabled.";
        emit errorChanged();
        emit storageReady();
        emit storageChanged();
    }})) {
        storage->loading = false;
        failure = "Could not start profile loading. Reopen the editor.";
    }
}

void Desk::stage()
{
    if (!storage || storage->loading || storage->dirty) return;
    storage->dirty = true;
    emit storageChanged();
    QTimer::singleShot(0, this, &Desk::submitChanges);
}

void Desk::retainCopySource(const QString &profile)
{
    if (storage) storage->copySources.insert(profile);
}

void Desk::recordProfileMove(const QString &from, const QString &to)
{
    if (storage) storage->moves.append(QJsonArray{from, to});
}

void Desk::submitChanges()
{
    if (!storage || !storage->dirty || storage->writing || storage->failed || linking || writingScripts) return;
    storage->writing = true;
    storage->dirty = false;
    const auto failed = [this, copies=storage->copySources,
                         moves=storage->moves, names=storage->notify] {
        storage->writing = false;
        storage->copySources.unite(copies);
        for (qsizetype i = moves.size(); i > 0; --i) storage->moves.prepend(moves.at(i - 1));
        storage->notify.unite(names);
        storage->failed = storage->dirty = true;
        emit errorChanged();
        settleStorage();
    };
    auto commit = [this, dir=directory, before=storage->committed,
                   after=Storage::Snapshot(*this), moves=storage->moves,
                   copies=storage->copySources, names=storage->notify, failed](std::stop_token) -> jobs::Delivery {
        bool cleanupPending = false;
        const bool ok = after.write(dir, before, copies, cleanupPending);
        // The draft may already contain another gesture by delivery time.
        // Publish exactly the index written here, including index-only edits.
        const auto receipt = ok ? crosspoint::publication::receipt(before.state, after.state, moves) : QByteArray{};
        if (!ok) return failed;
        return [this, cleanupPending, after, receipt, names] {
            storage->writing = false;
            // Pickers may have opened after submission. Keep their
            // baseline when this older snapshot completes.
            auto &original = storage->committed;
            const bool routingSaved = original.state.value("follow").toBool() != after.state.value("follow").toBool()
                || original.state.value("pin").toString() != after.state.value("pin").toString();
            const bool refreshRoster = crosspoint::rosterSettingsChanged(original.state, after.state);
            const bool keep = after.state.value("closeToTray").toBool(true);
            if (keep != original.state.value("closeToTray").toBool(true))
                storage->closeResult = keep ? crosspoint::keepAfterClose : crosspoint::exitAfterClose;
            auto late = original.presets;
            late.insert(after.presets);
            original = after;
            if (after.backup) {
                pendingBackup.reset();
                original.backup.reset();
            }
            original.presets = std::move(late);
            if (routingSaved)
                emit routingChanged();
            if (refreshRoster)
                projectDevices();
            if (cleanupPending) {
                failure = "Changes saved. An old profile or macro library was kept. Review the files before reusing the name.";
                emit errorChanged();
            }
            // A later edit may fail or be abandoned. Send committed
            // access changes now and coalesce only profile refreshes.
            storage->published.unite(names);
            if (!receipt.isEmpty()) emit preferencesSaved(receipt);
            settleStorage();
        };
    };
    if (!jobs::submit(this, "crosspoint.commit", jobs::Lane::Write, jobs::Priority::Control,
                      std::move(commit), {.resource="crosspoint.files", .onFailure=failed})) {
        storage->writing = false;
        storage->dirty = true;
        QTimer::singleShot(100, this, &Desk::submitChanges);
    } else {
        storage->copySources.clear();
        storage->moves = {};
        storage->notify.clear();
    }
}

void Desk::settleStorage()
{
    if (storage->dirty && !storage->failed) submitChanges();
    if (!saving()) {
        storage->published.unite(std::exchange(storage->notify, {}));
    }
    if (!saving() || saveFailed())
        for (const auto &name : std::exchange(storage->published, {})) emit profileSaved(name);
    if (!saving()) emit persisted();
    emit storageChanged();
}

void Desk::retrySave()
{
    if (!saveFailed()) return;
    storage->failed = false;
    emit errorChanged();
    emit storageChanged();
    submitChanges();
}

bool Desk::canDiscard() const
{
    return saveFailed() && !storage->writing && !loginWriting && !editingLibrary && !linking && !writingScripts;
}

void Desk::finishEditor(bool quit, bool discard)
{
    // The window reviews drafts and owns the exit request. A storage
    // completion alone cannot decide whether to terminate the session.
    if (discard ? !canDiscard() : saving()) return;
    emit exitRequested(quit && !sample ? crosspoint::quitSession : 0);
}

void Desk::reportSaved(const QString &name)
{
    if (storage) storage->notify.insert(name);
    else emit profileSaved(name);
}

void Desk::scriptOperation(const QString &profile, const QString &action, const QString &id,
                           const QString &name, const QString &source, bool reviewed, int outputs,
                           const QStringList &selection)
{
    namespace scripts = crosspoint::scripts;
    const bool open = action == "open";
    const auto reject = [&](const QString &reason) { emit studio->ready(action, {}, {}, reason); };
    if (saving() || loading() || saveFailed() || invalid)
        return reject("Wait for profile changes to finish, then try again.");
    if (!names.contains(profile) || profile == "Defaults")
        return reject("Choose Desktop or a game profile.");
    const auto unit = studio->unit;
    const bool mouse = studio->mouse;
    if (outputs && !sample) {
        const auto available = devices();
        if (!std::any_of(available.cbegin(), available.cend(), [&](const auto &item) {
            const auto dev = item.toMap();
            const auto kind = mouse ? crosspoint::hardware::Kind::Mouse : crosspoint::hardware::Kind::Keyboard;
            return dev["uid"] == unit && crosspoint::acceptsGrant(dev, kind, crosspoint::InputGrant::Assignments);
        })) return reject("Reconnect the identified device before allowing a script.");
    }
    const scripts::Book original{studio->revision, studio->links, studio->entries, studio->access};
    const auto snapshot = Storage::Snapshot(*this).index();
    const scripts::Library shownBank{studio->library, studio->definitions};
    const auto library = crosspoint::macroLibrary(snapshot, profile);
    const scripts::Library preview{library, sample ? sampleMacros.value(library) : QJsonObject{}};
    const bool submitted = jobs::submit(this, "crosspoint.scripts", open ? jobs::Lane::Io : jobs::Lane::Write,
        jobs::Priority::Control, [this, dir=directory, demo=sample, profile, action, id, name, source, reviewed,
                                 original, snapshot, open, unit, mouse, outputs, shown=studio->controls,
                                 shownBank, preview, selection](std::stop_token) {
            auto result = original;
            auto selected = id;
            QString issue;
            const auto disk = demo ? std::optional(snapshot) : crosspoint::readIndex(dir);
            Storage::Snapshot baseline;
            baseline.state = disk.value_or(QJsonObject{});
            const auto bank = demo ? preview : disk ? scripts::library(dir, *disk, profile) : scripts::Library{};
            auto controls = shown;
            if ((open || outputs) && !demo && !unit.isEmpty() && disk) {
                controls.clear();
                const auto layers = crosspoint::readProfileLayers(dir, profile, *disk, unit);
                if (layers)
                    if (auto values = crosspoint::activeAssignments(dir, *disk, profile, unit, layers->base, layers->active, mouse))
                        if (auto map = crosspoint::actions::compile(*values, mouse))
                            controls = map->scriptControls(mouse);
            }
            if (!disk || baseline.index() != snapshot)
                issue = "Profiles changed on disk. Reopen the editor before saving.";
            else if (open) {
                if (demo) {
                    result.links = snapshot.value("scriptLinks").toObject();
                    result.access = snapshot.value("scriptAccess").toObject();
                }
                else if (auto book = scripts::read(dir, *disk)) result = *book;
                else issue = "Cannot read the script library. Check its files and retry.";
                selected = result.links.value(profile).toString();
            } else {
                if (outputs && shown != controls)
                    issue = "Assignments changed. Reopen Scripts before allowing access.";
                else if (outputs && !selection.isEmpty() && bank != shownBank)
                    issue = "Shared macros changed. Reopen Scripts before allowing access.";
                else if (action == "allow" || action == "forget")
                    issue = scripts::authorize(result, profile, unit, selected, controls, mouse, outputs, bank, selection);
                else
                    issue = scripts::edit(result, profile, action, selected, name, source, reviewed);
                if (issue.isEmpty() && !demo && !scripts::publish(dir, *disk, original, result))
                    issue = "Could not save. Check permissions or changes to the script library. Export the draft before reloading.";
            }
            QByteArray receipt;
            if (issue.isEmpty() && !open && !demo) {
                auto next = snapshot;
                scripts::apply(next, result);
                receipt = crosspoint::publication::receipt(snapshot, next);
            }
            const auto rows = issue.isEmpty() ? ScriptStudio::catalogRows(result.entries, result.links) : QVariantList{};
            const auto macros = issue.isEmpty() ? scripts::choices(bank) : QVariantList{};
            const bool approved = issue.isEmpty() && scripts::approved(result,profile,unit,controls,mouse,bank);
            return [this, open, action, result, rows, selected, issue, profile, controls,
                    bank, macros, approved, receipt, before=original.access] {
                writingScripts = studio->working = false;
                if (issue.isEmpty()) {
                    studio->loaded = true;
                    studio->rows = rows;
                    studio->entries = result.entries;
                    studio->revision = result.revision;
                    studio->links = result.links;
                    studio->access = result.access;
                    studio->controls = controls;
                    studio->approved = approved;
                    studio->library = bank.id;
                    studio->definitions = bank.entries;
                    studio->macroRows = macros;
                    if (!open) {
                        scripts::apply(state, result);
                        if (storage) {
                            scripts::apply(storage->committed.state, result);
                            if (!receipt.isEmpty()) emit preferencesSaved(receipt);
                            // The active profile may share this script with the edited one.
                            if (before.value(active()) != result.access.value(active()))
                                emit profileSaved(active());
                        }
                    }
                }
                emit studio->busyChanged();
                emit studio->ready(action, selected, result.links.value(profile).toString(), issue);
                if (storage) settleStorage();
                else emit storageChanged();
            };
        }, {.resource="crosspoint.files", .onFailure=[this,action] {
            writingScripts = studio->working = false;
            emit studio->busyChanged();
            emit studio->ready(action, {}, {}, "Script operation interrupted. Check the library.");
            if (storage) settleStorage();
            else emit storageChanged();
        }});
    if (!submitted) return reject("The script library is busy. Try again.");
    writingScripts = studio->working = true;
    emit studio->busyChanged();
    emit storageChanged();
}

void Desk::queryLogin(std::optional<bool> requested)
{
    if (loginPending || (requested && !loginRead)) return;
    loginPending = true;
    loginWriting = requested.has_value();
    emit loginChanged();
    if (loginWriting) emit storageChanged();

    const auto finish = [this, requested](std::optional<bool> enabled, const QString &error) {
        loginPending = loginWriting = false;
        const bool confirmed = loginRead;
        loginRead = enabled.has_value();
        if (enabled) loginEnabled = *enabled;
        // A focus refresh must not dismiss a write failure.
        if (requested || !enabled || !confirmed)
            loginError = error;
        emit loginChanged();
        if (requested) {
            if (!error.isEmpty()) emit loginSaveFailed();
            settleStorage();
        }
    };
    const auto fail = [finish] { finish({}, "Could not confirm login settings."); };
    const auto lane = requested ? jobs::Lane::Write : jobs::Lane::Io;
    if (!jobs::submit(this, "crosspoint.login", lane, jobs::Priority::Visible,
            [requested, finish](std::stop_token) {
                const auto entry = crosspoint::loginEntry();
                auto error = requested ? entry.set(*requested) : QString{};
                const bool enabled = entry.enabled();
                if (requested && enabled != *requested && error.isEmpty())
                    error = "Plasma Autostart does not match the requested setting.";
                return [finish, error, enabled] { finish(enabled, error); };
            }, {.resource="crosspoint.login", .onFailure=fail}))
        fail();
}

namespace
{
constexpr char gameFile[] = "gamestate_integration_crosspoint.cfg";

int configFolder(const QString &game, const crosspoint::game::Integration &source, bool create)
{
    if (game.isEmpty() || !QDir::isAbsolutePath(game) || game.contains(QChar::Null))
        return -1;
    // Steam's library root is canonical. Follow no redirected component
    // below it, and keep the resulting directory open through publication.
    constexpr int flags = O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    int folder = ::open("/", flags);
    const auto path = game + "/" + source.configPath;
    for (const auto &part : QFile::encodeName(path).split('/')) {
        if (part.isEmpty())
            continue;
        if (folder < 0)
            return -1;
        const int child = part == ".." ? -1 : ::openat(folder, part.constData(), flags);
        ::close(folder);
        folder = child;
    }
    if (folder < 0 || !source.createSubdirectory)
        return folder;
    auto close = qScopeGuard([folder] { ::close(folder); });
    constexpr char subdir[] = "gamestate_integration";
    if (create && ::mkdirat(folder, subdir, 0700) && errno != EEXIST)
        return -1;
    return ::openat(folder, subdir, flags);
}

// The checked bytes must still belong to the exact regular file we opened.
// The name can be replaced while saving profiles.json or reading the file.
bool currentFile(int folder, int fd, const QByteArray &expected)
{
    struct stat opened{}, named{};
    if (::fstat(fd, &opened) || !S_ISREG(opened.st_mode) || opened.st_size != expected.size())
        return false;
    QByteArray data(expected.size(), Qt::Uninitialized);
    return ::pread(fd, data.data(), data.size(), 0) == expected.size() && data == expected &&
           !::fstatat(folder, gameFile, &named, AT_SYMLINK_NOFOLLOW) &&
           named.st_dev == opened.st_dev && named.st_ino == opened.st_ino &&
           named.st_size == opened.st_size && named.st_mtim.tv_sec == opened.st_mtim.tv_sec &&
           named.st_mtim.tv_nsec == opened.st_mtim.tv_nsec;
}

int reservePort(int fd)
{
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof(address);
    if (fd < 0 || ::bind(fd, reinterpret_cast<sockaddr *>(&address), length) ||
        ::getsockname(fd, reinterpret_cast<sockaddr *>(&address), &length))
        return 0;
    return ntohs(address.sin_port);
}
}

QString Desk::linkGame(bool enable, const QString &appId)
{
    if (sample || invalid || storage)
        return "Cannot change this game link.";
    const auto before = crosspoint::readIndex(directory);
    Storage::Snapshot disk;
    if (!before)
        return "Cannot read the game configuration.";
    disk.state = *before;
    if (disk.index() != Storage::Snapshot(*this).index())
        return "The game configuration changed. Reopen the editor.";
    bool saved = false;
    const auto issue = changeLink(enable, appId, steam, state, [&](const QJsonObject &next) {
        saved = crosspoint::readIndex(directory) == before && save(next);
        return saved;
    });
    if (saved)
        emit preferencesChanged();
    return issue;
}

QString Desk::changeLink(bool enable, const QString &appId, const QString &steam, QJsonObject next,
                         const std::function<bool(const QJsonObject &)> &commit)
{
    using namespace reliquary::steamgames;
    const auto *source = crosspoint::game::catalog().find(appId);
    if (!source || enable == next.contains(source->key))
        return "Cannot change this game link.";
    const auto &key = source->key;
    if (!enable) {
        // Revoke first, even if the game was moved, removed or reinstalled.
        const auto contents = source->configuration(next.take(key).toObject());
        if (!commit(next))
            return "Could not save the change.";
        const int folder = configFolder(gameDirectory(steam.isEmpty() ? steamRoot() : steam, appId), *source, false);
        if (folder < 0)
            return "Disconnected. Could not locate the game file.";
        auto closeFolder = qScopeGuard([folder] { ::close(folder); });
        const int file = ::openat(folder, gameFile, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
        if (file < 0 && errno == ENOENT)
            return {};
        auto closeFile = qScopeGuard([file] { if (file >= 0) ::close(file); });
        if (file < 0 || contents.isEmpty() || !currentFile(folder, file, contents))
            return "Disconnected. The game file changed and was kept.";
        if (::unlinkat(folder, gameFile, 0))
            return "Disconnected. Could not remove the game file.";
        return {};
    }
    const auto root = steam.isEmpty() ? steamRoot() : steam;
    const int folder = configFolder(gameDirectory(root, appId), *source, true);
    if (folder < 0)
        return "Cannot open " + source->shortName + "’s configuration folder in Steam.";
    auto closeFolder = qScopeGuard([folder] { ::close(folder); });

    // Inactive games have saved ports but no listener. Keep a colliding
    // reservation open until the kernel assigns a distinct port.
    QSet<int> reserved;
    for (const auto &entry : crosspoint::game::catalog().all())
        reserved.insert(next.value(entry.key).toObject().value("port").toInt());
    QList<int> probes;
    auto release = qScopeGuard([&] {
        for (const int probe : probes)
            ::close(probe);
    });
    int port = 0;
    do {
        const int probe = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (probe < 0)
            return "No local port available.";
        probes.append(probe);
        port = reservePort(probe);
    } while (port && reserved.contains(port));
    if (!port)
        return "No local port available.";
    const QJsonObject link{{"token", QUuid::createUuid().toString(QUuid::Id128)}, {"port", port}};
    const auto contents = source->configuration(link);
    if (contents.isEmpty())
        return "Cannot generate the game configuration.";
    const int file = ::openat(folder, gameFile, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (file < 0)
        return "Cannot create the file. Check permissions or an existing link.";
    auto closeFile = qScopeGuard([file] { ::close(file); });
    const auto written = ::write(file, contents.constData(), contents.size());
    auto rollback = qScopeGuard([&] {
        if (currentFile(folder, file, contents.left(written < 0 ? 0 : written)))
            ::unlinkat(folder, gameFile, 0);
    });
    if (written != contents.size() || ::fsync(file))
        return "Could not write the game file.";
    // Steam can move or replace the install while the file is being
    // written. Verify its identity through the current manifest as well.
    const int current = configFolder(gameDirectory(root, appId), *source, false);
    auto closeCurrent = qScopeGuard([current] { if (current >= 0) ::close(current); });
    if (current < 0 || !currentFile(current, file, contents))
        return "The game configuration changed. Try again.";
    next.insert(key, link);
    if (!commit(next))
        return "Could not save the game link.";
    rollback.dismiss();
    return {};
}

void Desk::requestLink(bool enable, const QString &appId)
{
    if (!storage) {
        emit linkReady(linkGame(enable, appId));
        return;
    }
    if (saving() || loading() || invalid) {
        emit linkReady("Wait for the settings to finish saving.");
        return;
    }
    // The game and its index entry are one ordered operation. Retain the
    // existing revoke-first cleanup and never publish a speculative grant.
    linking = jobs::submit(this, "crosspoint.game", jobs::Lane::Write, jobs::Priority::Control,
        [this,dir=directory,root=steam,enable,appId,expected=storage->committed.index()](std::stop_token) {
            const auto disk = crosspoint::readIndex(dir);
            Storage::Snapshot before;
            before.state = disk.value_or(QJsonObject{});
            const auto key = crosspoint::game::linkKey(appId);
            std::optional<QJsonValue> stored;
            QByteArray receipt;
            const auto error = !disk || before.index() != expected
                ? QString("The game configuration changed. Reopen the editor.")
                : changeLink(enable, appId, root, before.state, [&](const QJsonObject &next) {
                    if (crosspoint::readIndex(dir) != disk || !crosspoint::saveIndex(dir, next)) return false;
                    stored = next.value(key);
                    receipt = crosspoint::publication::receipt(expected, next);
                    return true;
                });
            return [this, error, key, stored, receipt] {
                linking = false;
                if (stored) {
                    state.insert(key, *stored);
                    storage->committed.state.insert(key, *stored);
                    if (!receipt.isEmpty()) emit preferencesSaved(receipt);
                    emit preferencesChanged();
                }
                emit linkReady(error);
                settleStorage();
            };
        }, {.resource="crosspoint.files", .onFailure=[this] {
            linking = false;
            emit linkReady("Could not confirm the link. Check the profile.");
            settleStorage();
        }});
    if (!linking) emit linkReady("Busy. Try again.");
    emit storageChanged();
}
