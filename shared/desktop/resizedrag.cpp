#include "resizedrag.h"

#include <QMouseEvent>

bool ResizeDrag::start(QWindow *host, int sides, QPointF point)
{
    stop();
    if (!host) return false;
    const bool started = host->startSystemResize(Qt::Edges::fromInt(sides));
#ifdef Q_OS_MACOS
    // Cocoa declines system resize for frameless windows.
    if (started) return true;
    window = host;
    edges = sides;
    origin = point;
    initial = host->geometry();
    host->installEventFilter(this);
    return true;
#else
    return started;
#endif
}

void ResizeDrag::stop()
{
    if (window) window->removeEventFilter(this);
    window = nullptr;
}

bool ResizeDrag::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != window || (event->type() != QEvent::MouseMove && event->type() != QEvent::MouseButtonRelease))
        return false;

    // A move and release can share local coordinates from before the
    // window moved. Remapping those through the new origin doubles the drag.
    const auto *mouse = static_cast<QMouseEvent *>(event);
    const auto delta = (mouse->globalPosition() - origin).toPoint();
    auto size = initial.size();
    if (edges & Qt::LeftEdge) size.rwidth() -= delta.x();
    if (edges & Qt::RightEdge) size.rwidth() += delta.x();
    if (edges & Qt::TopEdge) size.rheight() -= delta.y();
    if (edges & Qt::BottomEdge) size.rheight() += delta.y();
    QRect frame(initial.topLeft(), size.boundedTo(window->maximumSize()).expandedTo(window->minimumSize()));
    if (edges & Qt::LeftEdge) frame.moveRight(initial.right());
    if (edges & Qt::TopEdge) frame.moveBottom(initial.bottom());
    if (frame != window->geometry()) window->setGeometry(frame);
    return false;
}
