pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

Repeater {
    id: frame
    required property Window target
    required property bool framed
    model: frame.framed ? [Qt.LeftEdge, Qt.TopEdge, Qt.RightEdge, Qt.BottomEdge, Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge, Qt.LeftEdge | Qt.BottomEdge, Qt.RightEdge | Qt.BottomEdge] : []
    ResizeHandle {
        host: frame.target
        x: isLeft ? 0 : horizontal ? frame.target.width - width : 0
        y: isTop ? 0 : vertical ? frame.target.height - height : 0
        width: horizontal ? (diagonal ? 16 : 6) : frame.target.width
        height: vertical ? (diagonal ? 16 : 6) : frame.target.height
    }
}
