#pragma once

#include <QQuickPaintedItem>

// Only the stationary molded case is painted here. Text, controls and
// scrolling content stay in the Qt Quick scene at the window's native scale.
class Faceplate : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
public:
    // A shallow parallel view projects 6 mm of exposed key and an 18 mm
    // enclosure along the same axis. Both silhouettes retain their width.
    enum Projection { KeyDrop = 3, CaseDrop = 3 * KeyDrop, CornerRadius = 45 };
    Q_ENUM(Projection)

    void paint(QPainter *painter) override;
};
