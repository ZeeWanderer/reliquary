#pragma once

#include <QPointer>
#include <QWindow>
#include <QtQml/qqmlregistration.h>

// The MouseArea owns the grab and ends it on release or cancellation.
class ResizeDrag : public QObject {
    Q_OBJECT
    QML_ELEMENT
public:
    Q_INVOKABLE bool start(QWindow *host, int edges, QPointF origin);
    Q_INVOKABLE void stop();
private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    QPointer<QWindow> window;
    int edges = 0;
    QPointF origin;
    QRect initial;
};
