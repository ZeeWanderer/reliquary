module;
#include <QByteArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <optional>
#include <functional>
#include <memory>

export module crosspoint.profiles;
export import crosspoint.paths;

export namespace crosspoint
{
QVariantMap factory();
QVariantMap commandDefaults(const QString &application, const QJsonObject &book = {});
QVariantMap commandCategories(const QString &application, const QJsonObject &book = {});
QString commandRevision(const QJsonObject &index, const QString &application);
QJsonObject readCommands(const QString &directory, const QString &revision);
QString saveCommands(const QString &directory, const QJsonObject &book);
bool importedCommand(const QString &field);
bool importedColor(const QString &field);
QVariantMap keyPalette(const QVariantMap &base, const QVariantMap &local, const QVariantMap &commands = {},
                       const QVariantMap &categoryIds = {});
// Explicit device permissions live in the index, outside imported edits.
QMap<QString, bool> keyboardSettings(const QJsonObject &index);
QJsonObject outputPlans(const QJsonObject &index);
QJsonObject activeOutputPlans(const QJsonObject &plans, const QJsonObject &locks, const QString &active);
void setOutputPlan(QJsonObject &index, const QString &owner, const QString &unit, const QString &mode);
void forgetOutput(QJsonObject &index, const QString &unit, bool typingOnly = false);
QVariantMap observedLighting(const QVariantMap &state, const QString &unit, bool typing);
QString savedKeyboardLink(const QJsonObject &index, const QString &id);
QSet<QString> keyboardGrants(const QJsonObject &index, const QString &name);
inline QSet<QString> gameModeSettings(const QJsonObject &index) { return keyboardGrants(index, "gameMode"); }
enum class Preset { KeySet, Equalizer, Sensitivity, Animation, GameMode, Macro, Voice, VoiceEffects };
// A standalone value is suitable for a backup or inspection. Linked
// macros require a separate ownership check against the profile index.
bool validProfileValue(const QString &field, const QJsonValue &value);
// Backup documents carry one profile's explicit settings only.
QByteArray backupDocument(const QString &identity, const QString &name, const QString &description,
                          const QJsonObject &edits);
QJsonObject parseBackup(const QByteArray &bytes);
std::optional<QJsonObject> freezeBackup(const QJsonObject &index, const QString &name, QJsonObject edits,
                                       const std::function<std::optional<QJsonObject>(const QString &)> &read);
QStringList backupIds(const QString &directory, bool *complete = nullptr);
QByteArray readBackup(const QString &directory, const QString &id);
// Writers hold the editor lease. Never overwrite an existing archive or
// remove one whose bytes no longer match the reviewed revision.
bool saveBackup(const QString &directory, const QString &id, const QByteArray &bytes);
bool discardBackup(const QString &directory, const QString &id, const QByteArray &expected);
bool validSensitivity(const QJsonObject &fields);
bool validPresets(Preset kind, const QJsonObject &collection);
std::optional<QJsonObject> readPresets(const QString &directory, Preset kind);
std::optional<QJsonObject> editPreset(Preset kind, QJsonObject collection, const QString &from,
                                      const QString &to, const QJsonObject &fields);
bool savePresets(const QString &directory, Preset kind, const QJsonObject &before, const QJsonObject &after);
bool macroId(const QString &id);
bool macroReference(const QJsonObject &value);
QString macroLibrary(const QJsonObject &index, const QString &profile);
struct MacroCopy {
    QString library;
    bool fresh = false;
    QJsonObject before, after;
};
// An empty library needs no save. Only publish a fresh owner mapping
// with a successful copy. Invalid links leave the supplied edits intact.
std::optional<MacroCopy> planMacroCopy(const QJsonObject &index, const QString &source,
                                      const QString &targetOwner, QJsonObject &edits,
                                      const std::function<std::optional<QJsonObject>(const QString &)> &read);
bool validMacroLibrary(const QJsonObject &entries);
std::optional<QJsonObject> readMacroLibrary(const QString &directory, const QString &library);
bool saveMacroLibrary(const QString &directory, const QString &library, const QJsonObject &before,
                      const QJsonObject &after);
void discardMacroLibrary(const QString &directory, const QString &library);
bool discardMacroLibrary(const QString &directory, const QString &library, const QJsonObject &expected);
std::optional<QVariantMap> activeAssignments(const QString &directory, const QJsonObject &index,
                                              const QString &profile, const QString &unit,
                                              const QJsonObject &base, const QJsonObject &local, bool mouse);
QString normalize(QString id);
bool validMatch(const QString &normalized);
// These windows inspect the previous application instead of activating a profile.
const QStringList &editorWindowIds();
// Matching belongs to a game. Only its default owns IDs. Every other
// profile points directly to that default and keeps a separate override file.
QString gameOwner(const QJsonObject &index, const QString &profile);
struct MatchIssue {
    int row = -1; // Position in the submitted fields, including blank rows.
    QString owner;
};
// Index only. A negative editor error leaves the input untouched.
int planGame(QJsonObject &index, const QString &name, const QStringList &matches,
             const QString &editing = {}, int pause = -1, const QString &group = {}, MatchIssue *issue = nullptr);
// All variants share the owner's matches. An empty list means manual
// switching. Pass stored IDs for exact replay of a reviewed change or undo.
int planMatches(QJsonObject &index, const QString &profile, const QStringList &matches,
                int pause = -1, bool stored = false);
bool protectedMatch(const QJsonObject &index, const QString &primary);
// Replay a saved new game without normalizing its IDs a second time.
int planStoredGame(QJsonObject &index, const QString &name, const QStringList &normalized);
bool reservedProfileName(const QJsonObject &index, const QString &name);
void setLedAccess(QJsonObject &index, const QString &appId, bool enabled);
QString selectedProfile(const QJsonObject &index, const QString &profile);
bool disabledProfile(const QJsonObject &index, const QString &profile);
bool setPin(QJsonObject &index, const QString &profile);
bool validVariants(const QJsonObject &index);
bool changeVariant(QJsonObject &index, const QString &profile, const QString &action);
bool cycleVariant(QJsonObject &index, const QString &active);
void renameVariant(QJsonObject &index, const QString &from, const QString &to = {});
QStringList applicationIds(const QJsonObject &index, const QString &profile);
std::optional<QJsonObject> readIndex(const QString &directory);
bool saveIndex(const QString &directory, QJsonObject value);
std::optional<QJsonObject> readOverrides(const QString &directory, const QString &name,
                                         const QJsonObject &index);
QVariantList profilePanels(std::optional<int> page = std::nullopt);
bool routingPanel(const QString &id);
int panelPage(const QString &id);
QStringList routingPanels(int page = -1);
QString panelFor(const QString &field);
QString panelKey(const QString &key);
// An empty owner releases a lock, even for an absent device or damaged profile.
bool setPanelOwner(QJsonObject &index, const QString &unit, const QString &panel, const QString &profile);
QString editOwner(const QJsonObject &index, const QString &profile, const QString &key);
void reassignLocks(QJsonObject &index, const QString &from, const QString &to = {});
using ProfileReader = std::function<std::optional<QJsonObject>(const QString &)>;
struct CyclePlan {
    QString game, error;
    QStringList members;
    int changed = 0, enabled = 0;
};
// Assign Profile Cycle to a unit/field across a game, including disabled
// variants. The caller reviews the previous actions before any writes.
CyclePlan planCycle(const QJsonObject &index, const QString &profile, const QString &key, const ProfileReader &read);
std::optional<QJsonObject> resolvePanels(const QJsonObject &index, const QString &profile,
                                         QJsonObject local, const QString &unit, const ProfileReader &read);
struct ProfileLayers {
    QJsonObject base, active;
};
// An accepted routing decision shared by workers. The first worker reads
// the layers once. Copies retain that revision across retries and callbacks.
class ProfileSnapshot {
    struct Data;
    std::shared_ptr<Data> data;
public:
    ProfileSnapshot(QString directory, QString profile, QJsonObject approved);
    const QString &name() const;
    const QJsonObject &index() const;
    std::optional<ProfileLayers> layers(const QString &unit) const;
};
std::optional<ProfileLayers> readProfileLayers(const QString &directory, const QString &profile,
                                              const QJsonObject &index, const QString &unit);
void discardOverrides(const QString &directory, const QString &name);
// The complete saved envelope is needed to distinguish an absent profile
// from an existing empty one, and to guard cleanup after a rename.
std::optional<QJsonObject> overrideDocument(const QString &directory, const QString &name);
bool discardOverrides(const QString &directory, const QString &name, const QJsonObject &expected);
bool writeOverrides(const QString &directory, const QString &name, const QJsonObject &edits);
// Under the writer lease, a missing expectation means create without replacing
// anything. An empty callback signals failure. Invoke it if the index save fails.
std::function<void()> stageOverrides(const QString &directory, const QJsonObject &index,
                                     const QString &name, const std::optional<QJsonObject> &expected,
                                     const QJsonObject &edits, const QJsonObject &creation = {});
// The caller holds the editor lease. Both snapshots map every known
// profile to its own sparse edits, including profiles with no overrides.
bool publishOverrides(const QString &directory, const QJsonObject &index,
                      const QJsonObject &before, const QJsonObject &after);
} // namespace crosspoint

namespace crosspoint
{
bool validRgb(const QString &color);
bool validPaintField(const QString &field, const QString &color);
}
