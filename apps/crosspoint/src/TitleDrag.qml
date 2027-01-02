pragma ComponentBehavior: Bound
import QtQuick

// Place behind the title controls. Request a system move only once per
// drag. A refused grab needs a fresh press.
MouseArea {
    objectName: "titleDrag"
    property point origin
    property bool moving: false
    onPressed: event => origin = Qt.point(event.x, event.y)
    onPressedChanged: if (!pressed) moving = false
    onPositionChanged: event => {
        if (!pressed || moving) return;
        if (Math.hypot(event.x - origin.x, event.y - origin.y) <= Qt.styleHints.startDragDistance) return;
        moving = true;
        Window.window.startSystemMove();
    }
}
