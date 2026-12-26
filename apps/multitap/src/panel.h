#pragma once
#include <QDBusMessage>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QTimer>
#include <QVariant>
#include <QWindow>
#include <functional>

class Panel final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.reliquary.Multitap")
    Q_PROPERTY(QVariantMap session READ session NOTIFY changed)
    Q_PROPERTY(QVariantList friends READ friends NOTIFY filtered)
    Q_PROPERTY(bool experimentalHosting READ experimentalHosting CONSTANT)
    Q_PROPERTY(bool demo READ demo CONSTANT)
    Q_PROPERTY(int startupFilter READ startupFilter WRITE setStartupFilter NOTIFY startupFilterChanged)
    Q_PROPERTY(QString launchOption READ launchOption CONSTANT)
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
    void startupFilterChanged();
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
    void update();
    void receive();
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
    const Environment environment;
    const bool sample;
    const bool experimental = qgetenv("MULTITAP_EXPERIMENTAL_HOSTING") == "1";
    bool confirmingExit = false;
    QProcess helper;
    QTimer watchdog{this}, poll{this}, launchDeadline{this};
    bool checking = false, listening = false, dispatchRequested = false;
    qint64 launcherPid = 0;
    int client = 0, attempts = 0, scan = 0;
    QString owner, requestedApp, requestedProfile;
    QStringList arguments;
    QVariantMap state;
    struct Friend {
        QVariantMap fields;
        QString search;
        bool online, starred;
    };
    QList<Friend> source;
    QVariantList visible;
    QSet<QString> stars;
    QString query;
    int mode = 0, initialFilter = 0;
};
