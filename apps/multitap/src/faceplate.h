#pragma once

#include <QQuickPaintedItem>

// Only the stationary molded case is painted here. Text, controls and
// scrolling content stay in the Qt Quick scene at the window's native scale.
class Faceplate : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool framed READ framed WRITE setFramed NOTIFY framedChanged)
public:
    // A shallow parallel view projects 6 mm of exposed key and an 18 mm
    // enclosure along the same axis. Both silhouettes retain their width.
    enum Projection { KeyDrop = 3, CaseDrop = 3 * KeyDrop, CornerRadius = 45 };
    Q_ENUM(Projection)

    bool framed() const { return rim; }
    void setFramed(bool value)
    {
        if (rim == value) return;
        rim = value;
        update();
        emit framedChanged();
    }
    void paint(QPainter *painter) override;

  signals:
    void framedChanged();

  private:
    bool rim = true;
};
