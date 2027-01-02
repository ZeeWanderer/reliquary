module;
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QTimer>
#include <functional>

export module crosspoint.audiolink;
import crosspoint.mixer;

export namespace crosspoint::audio
{
// One virtual device and one explicitly selected receiver per session.
// Only the connection between them is replaced on USB re-enumeration.
class AudioLink final : public QObject
{
public:
    enum class Direction { Playback, Voice };
    using Resolve = std::function<HeadsetSink()>;
    struct Path {
        QJsonObject device;
        int target = -1;
        QList<QPair<QString, QString>> missing;
        bool complete() const { return !device.isEmpty() && missing.isEmpty(); }
    };
    AudioLink(QObject *parent, Direction direction, QString unit, QString name, QString session, Resolve resolve);
    ~AudioLink() override;
    HeadsetSink endpoint();
    Path inspect(const HeadsetSink &sink);
    // One monitor snapshot followed by port and link deltas for this route.
    void resetObservation() { wiring.clear(); complete = false; }
    bool observe(const QJsonArray &batch, int receiver, int stream);
    void wait(qint64 serial, std::function<void()> silence,
              std::function<void(HeadsetSink, int)> resume, std::function<void(QString)> problem);
    void cancel();

private:
    void recover();
    void observeRecovery(const QJsonArray &batch);
    const bool voice;
    const QString unit, name, session;
    Resolve resolve;
    bool identified = false;
    QMap<int, QJsonObject> wiring;
    bool complete = false;
    int filter = -1;
    qint64 serial = 0;
    QProcess arrivals;
    QByteArray updates;
    enum class Observed { Unknown, Device, Port, Link };
    QMap<int, Observed> available;
    QTimer retry;
    int attempts = 0;
    std::function<void()> silence;
    std::function<void(HeadsetSink, int)> resume;
    std::function<void(QString)> problem;
};

namespace helper
{
bool nextBatch(QProcess &process, QByteArray &pending, QJsonArray &batch);
void stop(QProcess &process);
void start(QProcess &process, const QString &program, const QStringList &args);
QByteArray run(const QString &program, const QStringList &args);
}
}
