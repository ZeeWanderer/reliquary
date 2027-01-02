#pragma once
#include <QColor>
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QPointF>
#include <QTimer>
#include <QSet>
#include <QVariant>
#include <QUrl>
#include <functional>
#include <optional>
#include <memory>
#include <stop_token>

class Desk final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList voiceStages READ voiceStages CONSTANT)
    Q_PROPERTY(int hitDuration READ hitDuration CONSTANT)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QVariantMap guides READ guides NOTIFY guidesChanged)
    Q_PROPERTY(QVariantMap headsetInfo READ deviceInfo NOTIFY headsetInfoChanged)
    Q_PROPERTY(QVariantMap receiverSurvey READ survey NOTIFY surveyChanged)
    Q_PROPERTY(QVariantMap headsetState MEMBER headsetState NOTIFY headsetStateChanged)
    Q_PROPERTY(QVariantMap headsetIssues MEMBER headsetIssues NOTIFY headsetStateChanged)
    Q_PROPERTY(QVariantMap levels MEMBER levels NOTIFY levelsChanged)
    Q_PROPERTY(bool adjusting MEMBER adjusting NOTIFY levelsChanged)
    Q_PROPERTY(QObject *catalog READ gameCatalog CONSTANT)
    Q_PROPERTY(QObject *commandBrowser READ commandBrowser CONSTANT)
    Q_PROPERTY(QStringList titles READ titles NOTIFY titlesChanged)
    Q_PROPERTY(QVariantList variants READ variants NOTIFY titlesChanged)
    Q_PROPERTY(int initial READ initial NOTIFY storageReady)
    Q_PROPERTY(bool settingsReady READ settingsReady NOTIFY storageChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY storageChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY storageChanged)
    Q_PROPERTY(bool saveFailed READ saveFailed NOTIFY storageChanged)
    Q_PROPERTY(bool linking MEMBER linking NOTIFY storageChanged)
    Q_PROPERTY(bool canDiscard READ canDiscard NOTIFY storageChanged)
    Q_PROPERTY(int desktop READ desktop CONSTANT)
    Q_PROPERTY(bool demo READ demo CONSTANT)
    Q_PROPERTY(QVariantMap power READ power NOTIFY preferencesChanged)
    Q_PROPERTY(bool powerReadable READ powerReadable NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantMap powerDefaults READ powerDefaults CONSTANT)
    Q_PROPERTY(bool idleSupported READ idleSupported CONSTANT)
    Q_PROPERTY(QVariantMap ledGames READ ledGames NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantMap gameLighting READ gameLighting NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantList integrations READ integrations CONSTANT)
    Q_PROPERTY(QVariantMap gameLinks READ gameLinks NOTIFY preferencesChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString active READ active NOTIFY routingChanged)
    Q_PROPERTY(bool activePinned READ activePinned NOTIFY routingChanged)
    Q_PROPERTY(bool following READ following NOTIFY routingChanged)
    Q_PROPERTY(bool followUnsaved READ followUnsaved NOTIFY routingChanged)
    Q_PROPERTY(bool pinUnsaved READ pinUnsaved NOTIFY routingChanged)
    Q_PROPERTY(QString pinned READ pinned NOTIFY routingChanged)
    Q_PROPERTY(bool automatic READ automatic NOTIFY routingChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY routingChanged)
    Q_PROPERTY(QVariantMap output MEMBER output NOTIFY outputChanged)
    Q_PROPERTY(QString animationRoute MEMBER animationRoute NOTIFY animationRouteChanged)
    Q_PROPERTY(bool connected MEMBER connected NOTIFY outputChanged)
    Q_PROPERTY(bool serviceStopped MEMBER serviceStopped NOTIFY serviceStoppedChanged)
    Q_PROPERTY(bool tray MEMBER tray NOTIFY trayChanged)
    Q_PROPERTY(bool closeToTray READ closeToTray NOTIFY preferencesChanged)
    Q_PROPERTY(bool savedCloseToTray READ savedCloseToTray NOTIFY storageChanged)
    Q_PROPERTY(bool closeToTrayWritten READ closeToTrayWritten NOTIFY storageChanged)
    Q_PROPERTY(QVariantMap alerts READ alerts NOTIFY preferencesChanged)
    Q_PROPERTY(QString paletteName READ paletteName WRITE setPaletteName NOTIFY paletteChanged)
    Q_PROPERTY(QStringList swatches READ swatches NOTIFY swatchesChanged)
    Q_PROPERTY(bool loginPending MEMBER loginPending NOTIFY loginChanged)
    Q_PROPERTY(bool loginWriting MEMBER loginWriting NOTIFY loginChanged)
    Q_PROPERTY(bool loginKnown READ loginKnown NOTIFY loginChanged)
    Q_PROPERTY(bool atLogin READ atLogin NOTIFY loginChanged)
    Q_PROPERTY(QString loginError MEMBER loginError NOTIFY loginChanged)
public:
    enum class Access { Direct, Editor };
    explicit Desk(const QString &directory, bool demo, QString deviceRoot = "/sys/bus/hid/devices",
                  QString steam = {}, Access access = Access::Direct);
    ~Desk() override;
    bool loading() const;
    bool settingsReady() const { return !invalid && !loading() && !saveFailed(); }
    int closeResult() const;
    bool saving() const;
    bool canDiscard() const;
    bool saveFailed() const;
    Q_INVOKABLE void retrySave();
    Q_INVOKABLE void finishEditor(bool quit, bool discard);
    bool tray = false;
    bool connected = false;
    bool serviceStopped = false;
    QVariantMap output;
    Q_INVOKABLE QVariantList keyboardLayout(int code) const;
    QVariantList voiceStages() const;
    int hitDuration() const;
    Q_INVOKABLE QVariantMap effectTiming(const QString &field) const;
    Q_INVOKABLE QPointF beginAim(double width, double height, double radius);
    Q_INVOKABLE QVariantMap aimPress(double x, double y);
    Q_INVOKABLE void endAim();
    Q_INVOKABLE double damage(double x, double phase) const;
    Q_INVOKABLE QColor echoColor(QColor rest, QColor accent, double amount) const;
    Q_INVOKABLE void perform(const QString &id, const QString &action, int value = 0);
    Q_INVOKABLE QVariantMap actionList() const;
    Q_INVOKABLE QStringList quickActions(const QString &field) const;
    Q_INVOKABLE QVariantMap macroInput(const QString &action) const;
    Q_INVOKABLE QString commandAction(const QString &keys) const;
    Q_INVOKABLE bool validAction(const QString &field, const QVariant &value) const;
    Q_INVOKABLE QString actionLabel(const QVariant &value) const;
    Q_INVOKABLE bool sameMacro(const QVariantMap &a, const QVariantMap &b) const;
    Q_INVOKABLE QVariantMap shortcuts() const;
    Q_INVOKABLE int checkShortcut(const QVariantMap &definition);
    Q_INVOKABLE QVariantMap updateShortcut(const QVariantMap &expected, const QString &id,
                                           const QVariantMap &definition);
    Q_INVOKABLE QString localFile(const QUrl &url) const { return url.toLocalFile(); }
    Q_INVOKABLE QVariantMap shortcutNames() const;
    Q_INVOKABLE QVariantMap macros(int profile) const;
    Q_INVOKABLE QVariantList macroChoices(int profile) const;
    Q_INVOKABLE bool canLinkMacro(int profile, const QVariantMap &link, const QVariantMap &expected) const;
    Q_INVOKABLE QVariantMap updateMacro(int profile, const QVariantMap &expected, const QString &id,
                                        const QVariantMap &definition);
    Q_INVOKABLE QVariantMap detachMacro(int profile, const QString &key, const QVariantMap &link,
                                       const QVariantMap &definition);
    Q_INVOKABLE QString recordedKey(int key, int modifiers) const;
    Q_INVOKABLE int macroGap(int delay, int pause, bool last, bool loops, bool entersHold) const;
    Q_INVOKABLE int maxMacroSteps() const;
    Q_INVOKABLE int maxMacroTime() const;
    Q_INVOKABLE QObject *scripts();
    Q_INVOKABLE QString macroProblem(const QVariantMap &draft) const;
    Q_PROPERTY(QVariantMap outputAccess READ outputAccess NOTIFY outputAccessChanged)
    QVariantMap outputAccess() const;
    Q_INVOKABLE bool requestProfileOutput(int index, const QString &id, const QString &mode);
    Q_INVOKABLE bool releaseProfileOutput(const QString &id);
    Q_INVOKABLE bool keyboardMode(const QString &id, const QString &mode);
    Q_INVOKABLE QVariantMap keyPalette(const QVariantMap &base, const QVariantMap &local, const QVariantMap &commands,
                                      const QVariantMap &categories) const;
    Q_INVOKABLE void control(const QString &id, bool enable);
    void setOutput(const QVariantMap &state);
    Q_INVOKABLE QVariantMap diagnosticSnapshot() const;
    Q_INVOKABLE bool copyReport(const QStringList &lines) const;
    bool demo() const { return sample; }
    int desktop() const { return 1; }
    int initial() const;
    QVariantList devices() const { return units; }
    QStringList titles() const { return names; }
    QString error() const;
    QString active() const;
    bool activePinned() const;
    bool following() const;
    bool followUnsaved() const { return automatic() != committedIndex().value("follow").toBool(); }
    bool pinUnsaved() const { return pinned() != committedIndex().value("pin").toString(); }
    QString pinned() const;
    bool automatic() const;
    bool listening() const { return tracking; }
    bool closeToTray() const { return state.value("closeToTray").toBool(true); }
    bool savedCloseToTray() const { return committedIndex().value("closeToTray").toBool(true); }
    bool closeToTrayWritten() const { return closeResult() != 0; }
    QVariantMap alerts() const;
    Q_INVOKABLE void setAlert(const QString &key, bool enabled);
    QStringList swatches() const;
    QString paletteName() const;
    void setPaletteName(const QString &name);
    QVariantMap power() const;
    bool powerReadable() const;
    QVariantMap powerDefaults() const;
    bool idleSupported() const;
    Q_INVOKABLE bool setPower(const QString &uid, const QVariantMap &fields);
    Q_INVOKABLE bool previewPower(const QVariantMap &values, const QVariantMap &palette,
                                  const QVariantMap &fields, const QString &stage, int layoutCode = 0);
    Q_INVOKABLE bool validAnimation(const QVariantMap &data) const;
    Q_INVOKABLE QVariantMap animationTemplates() const;
    Q_INVOKABLE bool prepareDraft(const QVariantMap &draft, const QVariantMap &palette, int first = 0,
                                  const QString &keyboard = {});
    Q_INVOKABLE QVariantMap sampleDraft(qint64 elapsed = -1) const;
    Q_INVOKABLE void stopDraft();
    static QVariantMap samplerPicture(const QUrl &file, int variant);
    Q_INVOKABLE bool validSampler(const QVariantMap &layout) const;
    Q_INVOKABLE int requestStill();
    Q_INVOKABLE void cancelPicture(int ticket);
    Q_INVOKABLE int requestPicture(const QUrl &file, int variant);
    Q_INVOKABLE void requestLink(bool enable, const QString &appId = QStringLiteral("730"));
    Q_INVOKABLE int requestBackups(int profile, const QVariantMap &stored);
    Q_INVOKABLE int reviewBackup(const QString &id, const QString &revision);
    Q_INVOKABLE void releaseBackups();
    Q_INVOKABLE QVariantMap samplerColors(const QVariantMap &layout, const QByteArray &pixels, int boost) const;
    Q_INVOKABLE bool sameObject(const QVariantMap &a, const QVariantMap &b) const;
    Q_INVOKABLE bool previewPattern(QVariantMap values, const QVariantMap &palette, int layoutCode = 0);
    Q_INVOKABLE QVariantMap animation(qint64 elapsed = -1) const;
    Q_INVOKABLE void stopPreview();
    Q_INVOKABLE QVariantMap gamePreview(QVariantMap values, int scene, int time,
                                      const QString &appId = QStringLiteral("730")) const;
    QVariantMap ledGames() const;
    Q_INVOKABLE uint requestLedCheck(int profile, const QString &expected, const QUrl &folder);
    Q_INVOKABLE void cancelLedCheck(uint request);
    Q_INVOKABLE bool setLedGame(int profile, const QString &expected, bool enabled);
    QVariantMap gameLighting() const;
    Q_INVOKABLE bool setGameLighting(const QString &key, bool enabled);
    QVariantList integrations() const;
    QVariantMap gameLinks() const;
    QString linkGame(bool enable, const QString &appId = QStringLiteral("730"));
    Q_INVOKABLE bool setSwatch(const QString &color, bool keep);
    bool atLogin() const;
    bool loginKnown() const { return !storage || loginRead; }
    Q_INVOKABLE void setAtLogin(bool enable);
    Q_INVOKABLE void checkLogin();
    Q_INVOKABLE void setCloseToTray(bool enable);
    bool cycleProfile(const QString &expected);
    Q_INVOKABLE QVariantMap cyclePlan(int profile, const QString &key);
    Q_INVOKABLE bool applyCycle(const QVariantMap &plan, bool undo);
    void sessionState(const QString &name, bool listening, bool available, bool pinActive = false,
                      bool followEnabled = false);
    Q_SLOT void lostService();
    void open();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void watchReceivers(bool visible);
    Q_INVOKABLE void refreshReceivers();
    QVariantMap survey() const { return receiverSurvey; }
    Q_INVOKABLE int cachedFieldCount(int index) const;
    Q_INVOKABLE QVariantMap load(int index);
    bool store(int index, const QVariantMap &edits);
    Q_INVOKABLE QVariantList panelCatalog() const;
    Q_INVOKABLE QString panelFor(const QString &field) const;
    Q_INVOKABLE bool lockPanel(int index, const QString &unit, const QString &panel, bool lock);
    Q_INVOKABLE QStringList syncedFields(const QString &pattern) const;
    Q_INVOKABLE QVariantMap syncLighting(int index, const QString &unit, const QStringList &selected,
                                         const QVariantMap &expected);
    Q_INVOKABLE bool undoEdit(int index, const QVariantMap &before, const QVariantMap &after);
    Q_INVOKABLE QVariantMap storeEdit(int index, const QVariantMap &before, const QVariantMap &after, bool raw);
    Q_INVOKABLE bool remember(int index);
    Q_INVOKABLE bool pin(const QString &title);
    Q_INVOKABLE void follow(bool enable);
    Q_INVOKABLE int addGame(QString name, QString id, int editing = -1, int copyFrom = -1,
                            int pause = -1, const QStringList &alternates = {});
    Q_INVOKABLE QVariantMap submitGame(QString name, const QStringList &matches, int editing, int copyFrom, bool paused);
    Q_INVOKABLE bool paused(int index) const;
    QVariantList variants() const;
    QVariantMap variant(int index) const { return variants().value(index).toMap(); }
    Q_INVOKABLE int addVariant(QString name, int game, int copyFrom = -1);
    Q_INVOKABLE bool setVariant(int index, const QString &action);
    Q_INVOKABLE QString backUp(int profile, QString description);
    Q_INVOKABLE QVariantList backups(int profile, const QVariantMap &stored) const;
    Q_INVOKABLE QVariantMap restoreBackup(int profile, const QString &id, const QString &revision,
                                          const QVariantMap &expected);
    Q_INVOKABLE int copyBackup(int target, const QString &id, const QString &revision, QString name);
    Q_INVOKABLE bool deleteBackup(const QString &id, const QString &revision);
    Q_INVOKABLE bool removeGame(int index);
    QObject *gameCatalog();
    QObject *commandBrowser();
    Q_INVOKABLE bool openPresets(const QString &family);
    Q_INVOKABLE bool editPreset(const QString &family, const QString &from, QString to, const QVariantMap &fields);
    Q_INVOKABLE QString duplicatePreset(const QString &family, const QString &source, QString name, bool builtIn);
    Q_INVOKABLE QVariantMap presets(const QString &family) const;
    QVariantMap deviceInfo() const { return headsetInfo; }
    Q_INVOKABLE void checkHeadset(const QString &unit, int expected = -1, int requested = -1);
    Q_INVOKABLE void refreshHeadsetPresence();
    Q_INVOKABLE void readHeadsetEq(const QString &unit);
    Q_INVOKABLE void adjustHeadsetPower(const QString &unit, int expected = -1, int requested = -1);
    Q_INVOKABLE void adjustSidetone(const QString &unit, int expected = -1, int requested = -1);
    Q_INVOKABLE void mix(const QString &unit, const QString &control = {}, int level = -1);
    Q_INVOKABLE void watchMixer(const QString &unit);
    Q_INVOKABLE void holdMixer(bool pressed);
    Q_INVOKABLE QString match(int index) const;
    Q_INVOKABLE QStringList matchIds(int index) const;
    Q_INVOKABLE int matchOwner(const QString &id) const;
    Q_INVOKABLE void simulate(int index);
    QVariantMap guides() const;
    Q_INVOKABLE bool bookmarkGuide(const QString &product, const QString &topic);
    Q_INVOKABLE QString lastUnit() const;
    Q_INVOKABLE void selectUnit(const QString &id);
    Q_INVOKABLE QString savedDeviceName(const QString &id) const;
    Q_INVOKABLE QString renameDevice(const QString &id, const QString &value);
signals:
    void exitRequested(int result);
    void ledCheckReady(uint request, const QVariantMap &result);
    void storageChanged();
    void storageReady();
    void guidesChanged();
    void persisted();
    void preferencesSaved(const QByteArray &receipt);
    void pictureStatus(int ticket, const QString &message, bool failed);
    void pictureReady(int ticket, const QVariantMap &picture);
    void linkReady(const QString &issue);
    void backupsReady();
    void backupListingFailed();
    void backupReviewed(bool valid);
    void shortcutChecked(int ticket, const QString &error);
    void activeProfileChanged();
    void swatchesChanged();
    void paletteChanged();
    void outputChanged();
    void serviceStoppedChanged();
    void deviceRefreshRequested(bool headsetInfoOnly);
    void attachmentRefreshRequested();
    void effectRequested(const QString &unit, const QString &action, int value);
    void animationRequested(const QString &unit, const QString &offer, const QString &run, const QByteArray &data);
    void animationRouteChanged();
    void outputRequested(const QString &unit, bool enabled);
    void cachedFieldCountChanged(int index, int count);
    void profileSaved(const QString &name);
    void preferencesChanged();
    void outputAccessChanged();
    void loginChanged();
    void loginSaveFailed();
    void devicesChanged();
    void headsetConnectionChanged(const QString &unit);
    void titlesChanged();
    void collectionReady(QString family, bool ok);
    void headsetInfoChanged();
    void surveyChanged();
    void headsetStateChanged();
    void levelsChanged();
    void errorChanged();
    void routingChanged();
    void trayChanged();

private:
    friend class ScriptStudio;
    friend class CommandBrowser;
    class CommandBrowser *browser = nullptr;
    QMap<QString, QJsonObject> commandBooks;
    void scriptOperation(const QString &profile, const QString &action, const QString &id,
                         const QString &name, const QString &source, bool reviewed, int outputs = 0,
                         const QStringList &selection = {});
    class ScriptStudio *studio = nullptr;
    bool writingScripts = false;
    struct Storage;
    std::shared_ptr<Storage> storage;
    bool cached() const { return sample || bool(storage); }
    void startStorage();
    void requestCollection(const QString &family);
    static QString changeLink(bool enable, const QString &appId, const QString &steam, QJsonObject next,
                              const std::function<bool(const QJsonObject &)> &commit);
    void retainCopySource(const QString &profile);
    void recordProfileMove(const QString &from, const QString &to);
    void stage();
    void reportSaved(const QString &name);
    void submitChanges();
    void settleStorage();
    void scanDevices();
    void scanReceivers();
    void applyDevices(QVariantList next);
    void projectDevices();
    const QJsonObject &committedIndex() const;
    void queryLogin(std::optional<bool> requested);
    std::optional<QJsonObject> readProfile(const QString &name) const;
    bool loginEnabled = false, linking = false, shortcutsMissing = false;
    bool loginPending = false, loginWriting = false, loginRead = false;
    struct Reference;
    std::shared_ptr<Reference> monitorStill;
    void preparePicture(int ticket, const QUrl &file, int variant, const QByteArray &png = {});
    int pictureTicket = 0;
    QSet<QString> missingLibraries;
    bool save(const QJsonObject &next);
    enum class EditSource { Panel, Raw, Backup, Group, Undo };
    QVariantMap writeEdit(int index, const QVariantMap &before, const QVariantMap &after, EditSource source);
    int writeGame(QString name, const QStringList &matches, int editing, int copyFrom, int pause, int group,
                  const QJsonObject *restored = nullptr, QVariantMap *issue = nullptr);
    struct BackupChange {
        enum Action { Create, Remove, Check } action;
        QString id;
        QByteArray bytes;
    };
    std::optional<BackupChange> pendingBackup;
    struct ReviewedBackup {
        QString id, revision;
        QByteArray bytes;
        QJsonObject document;
    };
    ReviewedBackup reviewedBackup;
    QVariantList backupRows;
    QByteArray backupBytes(const QString &id) const;
    QJsonObject checkedBackup(const QString &id, const QString &revision) const;
    QMap<QString, QByteArray> sampleBackups;
    QMap<QString, QJsonObject> sampleMacros;
    QJsonObject sampleShortcuts;
    int shortcutTicket = 0;
    std::optional<QJsonObject> shortcutEntries() const;
    bool validMacroTargets(const QJsonObject &definition) const;
    using MacroVisitor = std::function<void(const QJsonObject &, const QString &, const QString &, const QString &)>;
    QVariantMap assignmentSnapshot(const QJsonObject &entries, const QString &owner,
                                   const std::function<QString(const QJsonValue &)> &identify,
                                   const MacroVisitor &visitMacro = {}) const;
    QString commitLibraryEdit(const QVariantList &sites, const QVariant &removed, bool notify,
                              const std::function<QString()> &commit);
    std::optional<QJsonObject> recoverShortcuts(QJsonObject edits) const;
    std::optional<QJsonObject> macroEntries(const QString &library) const;
    std::optional<QJsonObject> frozenEdits(const QString &profile, QJsonObject edits) const;
    QVariantMap assignedMacros(const QString &profile, const QVariantMap &raw,
                               const QVariantMap &projected, const QVariantMap &base) const;
    bool validLink(const QString &profile, const QJsonObject &link) const;
    bool copyMacroLinks(const QString &source, const QString &target, QJsonObject &next, QJsonObject &edits,
                        std::function<void()> &rollback);
    void gamesChanged();
    struct Trial;
    std::shared_ptr<Trial> trial;
    struct Preview;
    std::shared_ptr<Preview> preview;
    std::function<QVariantMap(qint64)> draftPreview;
    QString animationRoute, draftUnit, draftOffer, draftRun;
    void stopDraftOutput(bool interrupted);
    QVariantMap editsFor(const QString &name);
    bool sample, invalid = false, tracking = false, projectionFailed = false;
    bool reportedPin = false, reportedFollow = false;
    uint ledRequest = 0;
    QString directory, deviceRoot, steam, failure, foreground, loginError;
    QStringList names{"Defaults", "Desktop"};
    QVariantList detected, units;
    bool surveying = false;
    QVariantMap receiverSurvey;
    QJsonObject observations;
    QObject *libraryModel = nullptr;
    bool editingLibrary = false, adjusting = false;
    enum class HeadsetPanel { Mixer, Power, OnboardEq };
    struct HeadsetRead {
        HeadsetPanel panel;
        QString unit;
    };
    void queryHeadset(HeadsetPanel panel, const QString &unit, int expected = -1, int requested = -1);
    void retireHeadset(const QString &unit, bool receiverChanged);
    std::stop_source headsetRequest{std::nostopstate};
    std::stop_source mixRequest{std::nostopstate};
    void followMixer();
    QObject *mixerEvents = nullptr;
    QString watchedUnit, watchedPath;
    int mixerHolds = 0;
    bool readingMix = false, mixPending = false;
    QVariantMap levels, headsetState, headsetIssues, headsetInfo;
    std::stop_source noiseRequest{std::nostopstate};
    QString receiverConnection, infoConnection, nextMixRead;
    QSet<QString> demoNoise;
    QMap<QString, int> demoSidetone, demoTimers;
    std::optional<HeadsetRead> nextHeadsetRead;
    QFileSystemWatcher changes;
    QTimer settle;
    QTimer identityTimer;
    QMap<QString, int> identityAttempts;
    QJsonObject state;
    QMap<QString, QJsonObject> collections;
    QSet<QString> unreadable;
};
