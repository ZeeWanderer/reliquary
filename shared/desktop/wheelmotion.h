#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QtQml/qqmlregistration.h>

import reliquary.wheel;

class WheelMotion : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
public:
    bool running() const { return animating; }
    Q_INVOKABLE void turn(double current, double delta, double minimum, double maximum, double interfaceScale);
    Q_INVOKABLE double advance();
    Q_INVOKABLE void stop();
signals:
    void runningChanged();
private:
    bool animating = false;
    QElapsedTimer clock;
    reliquary::WheelSegment segment;
};
