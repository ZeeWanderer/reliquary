module;
#include <QByteArray>
#include <QString>
#include <functional>
#include <memory>

export module crosspoint.screencast;

export namespace crosspoint
{
// One explicit portal grant. Lighting delivers packed 64 × 36 RGB at up
// to ten frames per second. A reference delivers one bounded PNG after
// releasing its grant. An empty frame signals loss. Explicit stop is silent.
class ScreenCast
{
public:
    using Frames = std::function<void(const QByteArray &)>;
    using Status = std::function<void(const QString &)>;
    ScreenCast(Frames frames, Status status);
    ~ScreenCast();
    enum class Purpose { Lighting, Reference };
    void start(Purpose purpose = Purpose::Lighting);
    void stop();
    bool active() const;
    bool sampling() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
}
