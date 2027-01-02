pragma ComponentBehavior: Bound
import QtQuick

// A passive grab leaves clicks to the key. A horizontal pull from a
// list row takes over only after the platform drag threshold.
DragHandler {
    id: drag
    required property var board
    required property var action
    required property string caption
    property string fromSlot: ""
    property int ticket: -1
    target: null
    enabled: !!board
    acceptedButtons: Qt.LeftButton
    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
    yAxis.enabled: fromSlot !== ""
    cursorShape: Qt.ClosedHandCursor
    onGrabChanged: (transition, point) => {
        if (!board)
            return;
        if (transition === PointerDevice.GrabPassive) {
            ticket = board.epoch;
        } else if (transition === PointerDevice.GrabExclusive) {
            if (ticket === board.epoch)
                board.beginTransfer(drag, fromSlot, action, caption, point.scenePosition);
        } else if (transition === PointerDevice.UngrabExclusive) {
            if (point.state === EventPoint.Released)
                board.finishTransfer(drag, point.scenePosition);
            else
                board.cancelTransfer(drag);
        } else if (transition === PointerDevice.CancelGrabExclusive) {
            board.cancelTransfer(drag);
        }
    }
    onCentroidChanged: if (active && board) board.aim(drag, centroid.scenePosition)
    onActionChanged: {
        ticket = -1;
        if (active && board)
            board.cancelTransfer(drag);
    }
    Component.onDestruction: if (active && board) board.cancelTransfer(drag)
}
