module;
#include <QObject>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <stop_token>

export module crosspoint.mixer;
export namespace crosspoint
{
// Run endpoint discovery and changes off the GUI and session event loops.
struct HeadsetSink {
    QString name;
    qint64 serial = 0;
};
HeadsetSink headsetSink(const QString &usbPath);
// The running voice filter can bind a muted source behind its closed gate.
HeadsetSink headsetSource(const QString &usbPath);
HeadsetSink headsetMicrophone(const QString &usbPath);
// A mic test needs an audible physical endpoint, even when the desktop
// default is elsewhere. Throws a user-facing QString on any ambiguity.
qint64 headsetTestTarget(const QString &usbPath, bool input);
struct MixerChange {
    QString control;
    int value = -1;
    QVariantMap reading;
    std::function<bool()> attached;
};
QVariantMap headsetMix(const QString &usbPath, const MixerChange &edit = {}, std::stop_token stop = {});
// The owner is the visible editor. Destroy the returned object to unsubscribe.
QObject *watchMixer(QObject *owner, std::function<QVariantMap()> levels, std::function<void()> refresh);

// Serialize output and input shortcuts on the session event loop. A stale
// request cannot change routing or publish a result into a newer profile.
class AudioCycle
{
public:
    AudioCycle();
    ~AudioCycle();
    void next(bool input, std::function<bool()> current, std::function<void(QString)> done);

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
}
