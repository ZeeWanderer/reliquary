#pragma once

#include <QWindow>
#include <QtQml/qqmlregistration.h>

import reliquary.windowchrome;

class WindowChrome : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Qt::WindowFlags flags READ flags CONSTANT)
    Q_PROPERTY(bool nativeControls READ nativeControls CONSTANT)
    Q_PROPERTY(int leadingInset READ leadingInset NOTIFY leadingInsetChanged)
public:
    Qt::WindowFlags flags() const { return reliquary::windowchrome::flags(); }
    bool nativeControls() const { return !flags().testFlag(Qt::FramelessWindowHint); }
    int leadingInset() const { return inset; }

    Q_INVOKABLE void attach(QWindow *window)
    {
        reliquary::windowchrome::track(window, this, [this](int value) {
            if (inset == value) return;
            inset = value;
            emit leadingInsetChanged();
        });
    }
signals:
    void leadingInsetChanged();
private:
    int inset = 0;
};
