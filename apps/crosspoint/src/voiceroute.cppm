module;
#include <QString>
#include <QVariantMap>
#include <functional>
#include <memory>

export module crosspoint.voiceroute;
export import crosspoint.mixer;
import crosspoint.profiles;

export namespace crosspoint::audio
{
// The session owns one route per explicit start. Profile updates change
// the running filter without reopening the microphone or moving clients.
class VoiceRoute
{
public:
    using Report = std::function<void(const QVariantMap &)>;
    using Resolve = std::function<HeadsetSink()>;
    VoiceRoute(QString unit, QString pluginPath, Report report, Resolve resolve = {});
    ~VoiceRoute();
    void apply(const ProfileSnapshot &profile);

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
}
