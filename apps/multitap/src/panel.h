#pragma once
#include <QDBusMessage>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QTimer>
#include <QVariant>
#include <QWindow>
#include <functional>

class SessionPipe;

class Panel final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.reliquary.Multitap")
    Q_PROPERTY(QVariantMap session READ session NOTIFY changed)
    Q_PROPERTY(bool favoritesAvailable READ favoritesAvailable NOTIFY favoritesAvailableChanged)
    Q_PROPERTY(bool filtering READ filtering NOTIFY filteringChanged)
    Q_PROPERTY(QVariantList friends READ friends NOTIFY filtered)
    Q_PROPERTY(bool experimentalHosting READ experimentalHosting CONSTANT)
    Q_PROPERTY(bool demo READ demo CONSTANT)
    Q_PROPERTY(int startupFilter READ startupFilter WRITE setStartupFilter NOTIFY startupFilterChanged)
    Q_PROPERTY(bool autoGroup READ autoGroup WRITE setAutoGroup NOTIFY autoGroupChanged)
    Q_PROPERTY(bool checkSlots READ checkSlots WRITE setCheckSlots NOTIFY checkSlotsChanged)
    Q_PROPERTY(QVariantMap controllerSetup READ controllerSetup NOTIFY controllerSetupChanged)
    Q_PROPERTY(QString launchOption READ launchOption NOTIFY controllerSetupChanged)
  public:
    struct Environment {
        QString root, helper;
        std::function<int()> presence;
    };
    static void configureUi();
    explicit Panel(Environment local);
    Panel(bool demo, int guests, bool desktopDemo = false);
    ~Panel() override;
    QVariantMap session() const { return state; }
    bool favoritesAvailable() const { return settingsLoaded; }
    bool filtering() const { return pendingFilter; }
    QVariantList friends() const { return visible; }
    bool experimentalHosting() const { return experimental; }
    bool demo() const { return sample; }
    Q_INVOKABLE QString normalized(const QString &s) const;
    Q_INVOKABLE void search(const QString &query, int mode);
    Q_INVOKABLE void favorite(const QString &id);
    Q_INVOKABLE void command(const QVariantMap &request);
    Q_INVOKABLE void retry();
    Q_INVOKABLE void discover();
    Q_INVOKABLE QVariantMap display() const;
    Q_INVOKABLE void launch(const QString &app, const QString &profile);
    int startupFilter() const { return initialFilter; }
    void setStartupFilter(int filter);
    bool autoGroup() const { return prepareOnLaunch; }
    void setAutoGroup(bool enabled);
    bool checkSlots() const { return checkSteamSlots; }
    void setCheckSlots(bool enabled);
    QVariantMap controllerSetup() const { return setup; }
    Q_INVOKABLE void checkControllers();
    Q_INVOKABLE void configureScope(bool enable);
    QString launchOption() const;
    Q_INVOKABLE bool copyLaunchOption();
    Q_INVOKABLE void copyLink(const QString &token);
    Q_INVOKABLE void copyCompatibility();
    QPointer<QWindow> window;
  public slots:
    Q_SCRIPTABLE QString Control(const QStringList &words, bool demo, const QDBusMessage &call);
    Q_SCRIPTABLE void Activate(const QString &token, const QString &directory);
  signals:
    void changed();
    void filtered();
    void filteringChanged();
    void favoritesAvailableChanged();
    void startupFilterChanged();
    void autoGroupChanged();
    void checkSlotsChanged();
    void initialFilterLoaded();
    void controllerSetupChanged();
    void scopeFinished(bool success);
    void refreshing();
    void refreshed();
    void resetDirectory();
    void discovered(const QVariantList &games, const QString &recent);
    void notice(const QString &message);

  private:
    QString controlStatus() const;
    void completeControl(const QString &id, const QString &error);
    void resetControl();
    QString generation;
    QHash<QString, QDBusMessage> requests;
    static QString normalize(const QString &input);
    void update();
    void setFiltering(bool active);
    void receive(const QList<QJsonObject> &batch);
    void sendToHelper(const QVariantMap &request);
    void directory(const QJsonObject &snapshot);
    void setAccount(const QString &account);
    void loadFavorites();
    void clearDirectory();
    void completeProbe(bool launching, int pid, bool valid, bool exited, const QString &root);
    Panel(Environment local, bool demo, int guests, bool desktopDemo);
    void probe();
    void attach(int pid);
    void startHelper();
    void offline(const QString &message, bool retryable = true, const QVariantList &apiIssues = {});
    void status(const QVariantMap &snapshot);
    void waiting();
    void dispatch();
    void confirmLaunch();
    void finishLaunch(const QString &message = {});
    Environment environment;
    const bool sample;
    const bool experimental = qgetenv("MULTITAP_EXPERIMENTAL_HOSTING") == "1";
    bool confirmingExit = false;
    SessionPipe *helper = nullptr;
    bool running = false;
    QTimer watchdog{this}, poll{this}, launchDeadline{this};
    bool checking = false, listening = false, dispatchRequested = false;
    qint64 launcherPid = 0;
    int client = 0, attempts = 0, scan = 0;
    QString owner, requestedApp, requestedProfile;
    QStringList arguments;
    QVariantMap state, setup;
    unsigned checkNumber = 0;
    struct Contact {
        QVariantMap fields;
        QString search, id;
        bool online;
    };
    QList<Contact> source;
    bool indexing = false;
    bool preserving = false, filterEdited = false, settingsLoaded = false, pendingFilter = false;
    bool prepareOnLaunch = false;
    bool checkSteamSlots = false;
    quint64 directoryVersion = 0;
    QVariantList visible;
    QSet<QString> stars;
    QString query;
    int mode = 0, initialFilter = 0;
};
