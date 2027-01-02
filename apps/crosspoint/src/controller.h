#pragma once
#include <QDBusContext>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QJsonObject>
#include <QTemporaryFile>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>

class QSocketNotifier;

class Controller final : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.reliquary.Crosspoint")
public:
    using PowerReader = std::function<QVariantList(const QString &, QVariantList *)>;
    explicit Controller(QString directory, QString deviceRoot = "/sys/bus/hid/devices", PowerReader power = {});
    ~Controller() override;
    void start();
    void reload();
    void enableNotifications(const QString &icon);
    void setDeviceMonitoring(bool available);
    QByteArray connectionStatus() const { return observations; }
    void observeOutput(const QVariantMap &report);
    void describeMouseReviews(QVariantMap &report) const;
    void checkBattery(const QString &id, std::function<bool()> current);
    void setSampling(bool active);
    void clearEditorWatches();
    void revealInterruptedEditor(std::function<QString()> takeGrant, std::function<void(bool)> done);
    void setOutputLockWatch(bool active);
    void setVoiceActive(bool active);
    void cycleProfile(const QString &expected);
    bool acceptMatches(const QJsonObject &index, const QString &profile);
    QString active() const;
    bool activePinned() const { return !pin.isEmpty(); }
    bool following() const { return follow; }
    QJsonObject approvedIndex() const;
    QJsonObject gameLink() const;
    bool listening() const { return tracking; }
    bool closeToTray() const { return keep; }
    qint64 editorPid = 0;
    QString editor;
    // Read the owner only on an explicit status request. Never cache its full report.
    std::function<QVariantMap()> readOutput;
public slots:
    Q_SCRIPTABLE void Activate(const QString &token, const QString &mode);
    Q_SCRIPTABLE void Foreground(const QString &app, const QString &observer, bool inspecting);
    Q_SCRIPTABLE void Ready();
    Q_SCRIPTABLE void PreferencesChanged(const QByteArray &receipt);
    Q_SCRIPTABLE bool MatchesSaved(const QString &profile, const QString &revision);
    Q_SCRIPTABLE void RefreshDevices();
    Q_SCRIPTABLE void RefreshAttachments();
    Q_SCRIPTABLE QStringList UsbAttachments() const;
    Q_SCRIPTABLE QVariantMap KeyboardStatus(const QString &unit) const;
    Q_SCRIPTABLE QVariantMap PowerStatus(const QString &unit) const;
    Q_SCRIPTABLE void ProfileSaved(const QString &name);
    Q_SCRIPTABLE void Perform(const QString &unit, const QString &action, int value);
    Q_SCRIPTABLE void PreviewAnimation(const QString &unit, const QString &offer, const QString &run, const QByteArray &data);
    Q_SCRIPTABLE void Control(const QString &unit, bool enable);
signals:
    void cycleFailed(const QString &reason);
    void requested(const QString &token, const QString &mode);
    void attached();
    void effectRequested(const QString &unit, const QString &action, int value);
    void animationRequested(const QString &unit, const QString &offer, const QString &run, const QByteArray &data);
    void attachmentChanged(const QString &unit);
    void deviceReadingsExpired();
    void deviceResumed(const QString &unit);
    void screenAvailable(bool unlocked);
    void assignmentsChanged(const QSet<QString> &choices);
    void gameModeChanged(const QSet<QString> &choices);
    void keyboardsChanged(const QMap<QString, bool> &choices, const QSet<QString> &visualizers);
    void outputRequested(const QString &unit, bool enable);
    void refreshOutput(const QSet<QString> &panels = {});
    void powerChanged(const QJsonObject &settings);
    void traySummaryChanged(const QString &description);
    void connectionsChanged();
    void outputUpdate(bool updating);
    void changed();

private slots:
    void screenLocked(bool active);
    void prepareForSleep(bool active);
    void batteryEvent();
    void batteryProperties(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);
private:
    struct Notices;
    std::shared_ptr<Notices> notices;
    void reportCycleFailure(const QString &expected, const QString &reason);
    void configureAlerts(const QJsonObject *index);
    void suspendAlerts();
    bool batteryAlerts() const;
    void observeCharge(const QMap<QString, QVariantMap> &readings);
    QByteArray observations;
    void updateConnections(const QByteArray &next);
    struct Standby;
    std::shared_ptr<Standby> standby;
    void configurePower(const QJsonObject &prefs, const QMap<QString, bool> &choices);
    void refreshInventory(bool checkReceivers);
    void updateSuspendWatch();
    bool suspendWatch = false, suspending = false;
    void stopLow(const QString &unit);
    bool asynchronous = false;
    QHash<QString,quint64> effectGeneration;
    quint64 screenGeneration = 0, trackingGeneration = 0;
    void applyIndex(const std::optional<QJsonObject> &data);
    void readPreferences();
    QString publishingEditor, retiringEditor;
    QJsonObject pendingPreferences, approvedAccess, retiredAccess;
    enum class GrantUpdate { Load, RevokeOnly };
    void applyKeyboardAccess(const QJsonObject &index);
    void readPublication(bool allowRouting);
    bool applyPublication(const QJsonObject &index, bool allowRouting, const QString &reviewed = {});
    void applyRouting(const QJsonObject &index);
    void applyGameAccess(const QJsonObject &index, GrantUpdate update);
    void checkScreen(std::function<void()> after = {});
    int pendingChecks = 0;
    bool needsScreen() const;
    void updateScreen();
    void observeMice(const QVariantMap &report);
    QHash<QString, int> mouseReviews;
    int nextMouseReview();
    int lastMouseReview = 0;
    bool screenUnlocked = false;
    QString notificationTitle(const QString &id, const QString &fallback) const;
    void updateAssignments(const QSet<QString> &next);
    void updateKeyboards(const QMap<QString, bool> &choices, const QSet<QString> &audio = {});
    QSet<QString> visualizers, gameMode, assignments, mouseButtons, liveMice;
    auto beginOutputUpdate();
    void resolveOutputs();
    QMap<QString, bool> keyboards, deviceLights;
    QJsonObject profileOutputs, powerPreferences;
    QSet<QString> managedDpi, deviceAudio;
    bool sampling = false;
    QSet<QString> editorWatches;
    bool outputLockWatch = false;
    bool voiceActive = false;
    QDBusServiceWatcher *screen = nullptr;
    QSocketNotifier *publications = nullptr;
    bool installingWatch = false, waitingDirectory = false, verifyExchange = false;
    quint64 publicationGeneration = 0;
    QString observedProfile, cycleOrigin;
    std::stop_source cycles;
    QMap<QString, QByteArray> observedInputs;
    void observeProfiles(bool exchange);
    void refreshProfiles();
    void watchPublications(bool catchUp = false);
    void attachWatch(std::shared_ptr<int> descriptor, const QByteArray &pending);
    void startTracking();
    void retryTracking(quint64 attempt);
    void stopTracking();
    void setFollow(bool enabled);
    int trackingRetries = 0;
    bool keep = true, follow = false, tracking = false, editorFocused = false;
    QDBusServiceWatcher *watcher = nullptr;
    QHash<QString, QString> rules;
    QString directory, deviceRoot, foreground, compositor, pin;
    const PowerReader readPower;
    QHash<QString, QJsonObject> gameLinks;
    bool sdkPaused = false;
    QSet<QString> protectedMatches;
    QJsonObject routing, locks, deviceNames;
    std::optional<QTemporaryFile> script;
};
