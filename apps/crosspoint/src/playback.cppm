module;
#include <QString>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <optional>

export module crosspoint.playback;
export import crosspoint.mixer;
import crosspoint.profiles;

export namespace crosspoint::audio
{
// Entry point for the short-lived offline renderer, before any session threads.
int writeHeadphoneFilters();

// One lifetime per explicit start. All graph creation, process management
// and profile reads run off the session and receiver I/O threads.
class Playback
{
public:
    using Report = std::function<void(const QVariantMap &)>;
    using Resolve = std::function<HeadsetSink()>;
    Playback(QString unit, Report report, Resolve resolve = {});
    ~Playback();
    void apply(const ProfileSnapshot &profile, std::optional<bool> bypass = {});

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
}
