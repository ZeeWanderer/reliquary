#pragma once
#include <QObject>
#include <QVariantMap>
#include <memory>

class Desk;

// An editor-only, in-memory loop. No audio travels over the owner's IPC.
class MicTest final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool recording READ recording NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(double duration READ duration NOTIFY changed)
    Q_PROPERTY(double position READ position NOTIFY changed)
    Q_PROPERTY(int input READ input NOTIFY changed)
    Q_PROPERTY(int output READ output NOTIFY changed)
    Q_PROPERTY(bool clipped READ clipped NOTIFY changed)
    Q_PROPERTY(bool inputClipped READ inputClipped NOTIFY changed)
    Q_PROPERTY(bool silent READ silent NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList peaks READ peaks NOTIFY waveformChanged)

public:
    MicTest(Desk &desk, QObject *parent);
    ~MicTest() override;
    bool recording() const;
    bool playing() const;
    double duration() const;
    double position() const;
    int input() const;
    int output() const;
    bool clipped() const;
    bool inputClipped() const;
    bool silent() const;
    QString error() const;
    QVariantList peaks() const;
    Q_INVOKABLE void record(const QString &unit);
    Q_INVOKABLE void play();
    Q_INVOKABLE void configure(const QVariantMap &fields, bool original, int volume);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void clear();

signals:
    void changed();
    void waveformChanged();

private:
    struct Take;
    Desk &desk;
    std::unique_ptr<Take> take;
    QString failure;
    QString path(const QString &unit) const;
    void receive(const QByteArray &bytes);
    QByteArray next();
};
