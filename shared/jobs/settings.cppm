module;
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <functional>

export module reliquary.settings;

export namespace reliquary {
// Start after setting application identity. Read the snapshot only on the GUI thread.
void startSettings();
bool settingsLoaded();
void saveSettings(QObject *owner, std::function<void(bool)> done);
// Opportunistically consume a published snapshot before mapping the first window.
bool adoptReadySettings();
void settingsReady(QObject *owner, std::function<void()> ready);
class Settings {
public:
    QVariant value(const QString &key, const QVariant &fallback = {}) const;
    bool contains(const QString &key) const;
    QStringList keys(const QString &prefix) const;
    void setValue(const QString &key, const QVariant &value);
    void adopt(const QString &key, const QVariant &value);
    void remove(const QString &key);
    void beginGroup(const QString &name);
    void endGroup();
    QString fileName() const;
private:
    QString prefix;
};
}
