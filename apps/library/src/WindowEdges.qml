pragma ComponentBehavior: Bound
import QtQuick
import Reliquary.Desktop

Item {
    id: frame
    required property Window window
    required property int toolbarPadding
    required property int toolbarHeight
    z: 10

    readonly property int thickness: 6
    readonly property int inset: visible ? thickness : 0
    // The side walls leave room for a wider grip than the visible wood.
    property int grip: 12

    // Along the toolbar only the padding belongs to the resize grips.
    Repeater {
        model: [Qt.LeftEdge, Qt.RightEdge]
        ResizeHandle {
            host: frame.window
            width: frame.toolbarPadding
            height: frame.toolbarHeight - frame.toolbarPadding
            x: modelData === Qt.LeftEdge ? 0 : frame.width - width
            y: frame.toolbarPadding
        }
    }
    Repeater {
        model: [Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge, Qt.BottomEdge,
                Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge,
                Qt.LeftEdge | Qt.BottomEdge, Qt.RightEdge | Qt.BottomEdge]
        ResizeHandle {
            host: frame.window
            width: horizontal ? frame.grip : frame.width - 2 * frame.grip
            height: isTop ? frame.toolbarPadding : vertical ? frame.grip
                          : frame.height - frame.toolbarHeight - frame.grip
            x: isLeft ? 0 : horizontal ? frame.width - width : frame.grip
            y: isTop ? 0 : vertical ? frame.height - height : frame.toolbarHeight
        }
    }
}
