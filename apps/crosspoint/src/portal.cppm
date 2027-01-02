module;
#include <QDBusUnixFileDescriptor>
#include <QString>
#include <functional>
#include <memory>

export module crosspoint.portal;

export namespace crosspoint
{
// One nonpersistent grant per explicit start. Copy the descriptor or
// duplicate its fd before returning from Opened if it must outlive the call.
class Portal
{
public:
    enum class Kind { Monitor, Keyboard };
    using Opened = std::function<void(const QDBusUnixFileDescriptor &, const QString &)>;
    using Failure = std::function<void(const QString &)>;
    Portal(Kind kind, Opened opened, Failure failure, std::function<void()> opening = {});
    ~Portal();
    void start();
    void stop();

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
}
