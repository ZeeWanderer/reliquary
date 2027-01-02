#include "audition.h"
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <cmath>
#include <cstring>
import crosspoint.acoustics;
import reliquary.jobs;

// The targeted PipeWire process stays on one event thread from
// creation to teardown. A slow device cannot hold a GUI or shared I/O slot.
class AudioPreview final : public QObject
{
    Q_OBJECT
public:
    std::atomic<quint64> latest = 0;
    void close();
    QString play(quint64 ticket, int channel, double volume, qint64 target);
signals:
    void failed(quint64 ticket, QString message);
private:
    std::unique_ptr<QProcess> playback;
    QTimer *idle = new QTimer(this);
public:
    AudioPreview();
    ~AudioPreview() override;
};

AudioPreview::AudioPreview()
{
    idle->setSingleShot(true);
    connect(idle, &QTimer::timeout, this, &AudioPreview::close);
}
AudioPreview::~AudioPreview() { close(); }

Audition::Audition(QObject *parent) : QObject(parent) {}
Audition::~Audition()
{
    if (!thread) return;
    ++preview->latest;
    thread->quit();
    reliquary::jobs::beforeDrain([owner=std::move(thread)] { owner->wait(); });
}

QString Audition::play(int channel, double volume, qint64 target)
{
    using namespace crosspoint::audio;
    if (channel < 0 || channel >= int(channels.size()) || !std::isfinite(volume) || target <= 0)
        return "Headphone output unavailable";
    if (!preview) {
        thread = std::make_shared<QThread>();
        thread->setObjectName("Crosspoint headphone preview");
        preview = new AudioPreview;
        preview->moveToThread(thread.get());
        connect(thread.get(), &QThread::finished, preview, &QObject::deleteLater);
        connect(preview, &AudioPreview::failed, this, [this](quint64 ticket, const QString &error) {
            if (ticket == preview->latest) emit failed(error);
        });
        thread->start();
    }
    const auto ticket = ++preview->latest;
    QMetaObject::invokeMethod(preview, [worker=preview,ticket,channel,volume,target] {
        if (ticket != worker->latest) return;
        const auto error = worker->play(ticket, channel, volume, target);
        if (!error.isEmpty()) emit worker->failed(ticket, error);
    });
    return {};
}

void Audition::close()
{
    if (!preview) return;
    ++preview->latest;
    QMetaObject::invokeMethod(preview, &AudioPreview::close);
}

QVariantList Audition::curves() const
{
    QVariantList result;
    for (const auto &curve : crosspoint::audio::equalizerCurves) {
        QVariantList gains;
        for (int gain : curve.gains)
            gains.append(gain);
        result.append(QVariantMap{{"name", curve.name}, {"gains", gains}});
    }
    return result;
}
void AudioPreview::close()
{
    idle->stop();
    if (playback && playback->state() != QProcess::NotRunning) {
        playback->disconnect();
        playback->kill();
        playback->waitForFinished(250);
    }
    playback.reset();
}

QString AudioPreview::play(quint64 ticket, int channel, double volume, qint64 target)
{
    using namespace crosspoint::audio;
    const bool bass = channel == 3;
    close();
    const auto program = QStandardPaths::findExecutable("pw-cat");
    if (latest != ticket) return {};
    if (program.isEmpty())
        return "Install pw-cat to test the live output.";
    playback = std::make_unique<QProcess>();
    auto &player = *playback;
    connect(&player, &QProcess::errorOccurred, this, [this,ticket] { emit failed(ticket, "Cannot start the speaker test."); });
    connect(&player, &QProcess::finished, this, [this,ticket](int code) {
        if (code)
            emit failed(ticket, "Could not play through the 7.1 output.");
    });
    player.start(program, {"-p", "--raw", "--format", "s16", "--rate", QString::number(rate),
                           "--channels", "8", "--channel-map", "FL,FR,FC,LFE,RL,RR,SL,SR",
                           "--latency", "256", "--target", QString::number(target), "-P",
                           "{ node.dont-fallback = true node.dont-reconnect = true stream.dont-remix = true }", "-"});
    const auto signal = testSignal(bass);
    QByteArray data(signal.size() * 8, 0);
    for (int i = 0; i < signal.size(); i += 2) {
        qint16 sample = 0;
        std::memcpy(&sample, signal.constData() + i, 2);
        const auto scaled = qint16(sample * qBound(0., volume / 100., 1.));
        std::memcpy(data.data() + i * 8 + channel * 2, &scaled, 2);
    }
    player.write(data);
    player.closeWriteChannel();
    idle->start(1500);
    return {};
}

#include "audition.moc"
