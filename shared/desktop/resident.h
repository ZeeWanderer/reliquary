#pragma once
#include <QByteArray>
#include <QDBusObjectPath>
#include <QList>
#include <QObject>
#include <tuple>

namespace reliquary
{
using TrayPixmap = std::tuple<int, int, QByteArray>;
using TrayToolTip = std::tuple<QString, QList<TrayPixmap>, QString, QString>;

// Session-bus tray item. A Core-only owner decides how to present its UI.
class Resident final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierItem")
    Q_PROPERTY(QString Id READ id CONSTANT)
    Q_PROPERTY(QString Title READ title CONSTANT)
    Q_PROPERTY(QString Category READ category CONSTANT)
    Q_PROPERTY(QString Status READ status CONSTANT)
    Q_PROPERTY(QString IconName READ icon CONSTANT)
    Q_PROPERTY(reliquary::TrayToolTip ToolTip READ toolTip NOTIFY NewToolTip)
    Q_PROPERTY(bool ItemIsMenu READ itemIsMenu CONSTANT)
    Q_PROPERTY(QDBusObjectPath Menu READ menu CONSTANT)
public:
    explicit Resident(QString title, QString iconPath, bool settings = false, QString shortcut = {});
    ~Resident() override;
    void show(bool settings = false);
    QString shortcut() const { return shortcutLabel; }
    void openShortcut();
    bool hasSettings() const { return withSettings; }
    bool registered() const { return !service.isEmpty(); }
    // Publishing a local bus object does not mean a panel can display it.
    bool available() const { return hosted; }
    QString id() const;
    QString title() const;
    QString icon() const { return iconPath; }
    TrayToolTip toolTip() const;
    void setToolTip(const QString &subtitle);
    QString category() const { return "ApplicationStatus"; }
    QString status() const { return "Active"; }
    bool itemIsMenu() const { return false; }
    QDBusObjectPath menu() const { return QDBusObjectPath("/TrayMenu"); }
public slots:
    Q_SCRIPTABLE void Activate(int, int) { show(); }
    Q_SCRIPTABLE void SecondaryActivate(int, int) { emit secondary(); }
    Q_SCRIPTABLE void ProvideXdgActivationToken(const QString &token) { activation = token; }
    Q_SCRIPTABLE void Scroll(int delta, const QString &orientation) { emit scrolled(delta, orientation); }
signals:
    Q_SCRIPTABLE void NewToolTip();
    void secondary();
    void scrolled(int delta, const QString &orientation);
    void requested(const QString &token, bool settings);
    void shortcutRequested(const QString &token);
    void quitRequested();
    void availabilityChanged(bool available);

private slots:
    void checkHost();

private:
    void announce();
    void setHosted(bool);
    quint64 generation = 0;
    bool accepted = false, hosted = false;
    bool withSettings;
    QString appTitle, iconPath, activation, shortcutLabel, tip;
    QString service;
};
} // namespace reliquary
