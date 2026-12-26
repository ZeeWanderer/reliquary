pragma ComponentBehavior: Bound
import QtQuick

// Auto-scroll a held item in viewport coordinates. The owner keeps the
// pointer grab and decides which item is under it as the view moves.
FrameAnimation {
    required property Flickable view
    required property bool dragging
    required property real pointer
    required property real edge
    required property real speed // logical pixels per second
    property bool horizontal: false
    signal advanced()

    readonly property int direction: !dragging ? 0 : pointer < edge ? -1 :
        pointer > (horizontal ? view.width : view.height) - edge ? 1 : 0
    running: direction !== 0 && view.visible && (direction < 0
        ? !(horizontal ? view.atXBeginning : view.atYBeginning)
        : !(horizontal ? view.atXEnd : view.atYEnd))
    onTriggered: {
        // Limit travel after a stalled frame or a suspended window.
        const delta = direction * speed * Math.min(frameTime, 0.05)
        if (!delta) return
        if (horizontal) {
            const end = view.originX + view.contentWidth + view.rightMargin - view.width
            view.contentX = Math.max(view.originX, Math.min(end, view.contentX + delta))
        } else {
            const end = view.originY + view.contentHeight + view.bottomMargin - view.height
            view.contentY = Math.max(view.originY, Math.min(end, view.contentY + delta))
        }
        advanced()
    }
}
