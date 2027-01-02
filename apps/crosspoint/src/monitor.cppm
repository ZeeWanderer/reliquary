module;
#include <QByteArray>
#include <QString>
#include <functional>
#include <memory>

export module crosspoint.monitor;

export namespace crosspoint
{
// Playback only. Samples arrive on the owning event loop as native F32,
// 48 kHz interleaved stereo. An empty block marks a route discontinuity.
class Monitor
{
public:
    using Samples = std::function<void(const QByteArray &)>;
    using Status = std::function<void(const QString &)>;
    Monitor(Samples samples, Status status);
    ~Monitor();
    void setEnabled(bool enable);
    bool enabled() const;
    // True only while the current playback sink has recently supplied PCM.
    bool streaming() const;

private:
    class Impl;
    Samples samples;
    Status status;
    std::unique_ptr<Impl> impl;
};
}
