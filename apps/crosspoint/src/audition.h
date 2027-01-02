#pragma once
#include <QObject>
#include <QVariantList>
#include <memory>

class AudioPreview;

class Audition final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList curves READ curves CONSTANT)
    AudioPreview *preview = nullptr;
    std::shared_ptr<QThread> thread;

public:
    explicit Audition(QObject *parent);
    ~Audition() override;
    QVariantList curves() const;
    Q_INVOKABLE QString play(int channel, double volume, qint64 target);
signals:
    void failed(QString message);
public:
    Q_INVOKABLE void close();
};
