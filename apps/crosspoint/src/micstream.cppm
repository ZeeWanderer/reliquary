module;
#include <QByteArray>
#include <QString>
#include <functional>
#include <memory>

export module crosspoint.micstream;

export namespace crosspoint::audio
{
// One editor audition at a time. All callbacks run on the owning event
// loop. Recording and playback use native float, 48 kHz mono in memory.
class MicStream
{
public:
    MicStream(std::function<void(QByteArray)> captured, std::function<void(QString)> finished);
    ~MicStream();
    void record(const QString &usbPath);
    // Provide up to 50 ms per call. An empty block drains and finishes.
    void play(const QString &usbPath, std::function<QByteArray()> next);
    // Stop and replacement cancel all callbacks, including pending discovery.
    void stop();

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
}
