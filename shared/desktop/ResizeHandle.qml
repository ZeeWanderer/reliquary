pragma ComponentBehavior: Bound
import QtQuick

// The app sizes each hit target around its artwork and controls.
MouseArea {
    required property Window host
    required property int modelData
    readonly property bool isLeft: !!(modelData & Qt.LeftEdge)
    readonly property bool isTop: !!(modelData & Qt.TopEdge)
    readonly property bool horizontal: !!(modelData & (Qt.LeftEdge | Qt.RightEdge))
    readonly property bool vertical: !!(modelData & (Qt.TopEdge | Qt.BottomEdge))
    readonly property bool diagonal: horizontal && vertical
    signal resizeStarted()
    cursorShape: diagonal ? (isLeft === isTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor)
                          : horizontal ? Qt.SizeHorCursor : Qt.SizeVerCursor
    ResizeDrag { id: dragResize }
    onPressed: event => {
        if (dragResize.start(host, modelData, mapToGlobal(event.x, event.y))) resizeStarted()
    }
    onReleased: dragResize.stop()
    onCanceled: dragResize.stop()
}
