pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls

Controls.Control {
    id: bar
    property bool across: false
    property real origin
    signal shift(real delta)
    signal reset()
    implicitWidth: 4; implicitHeight: 4
    z: 1
    focusPolicy: Qt.StrongFocus
    Accessible.name: across ? "Resize rows" : "Resize columns"
    Accessible.role: Accessible.Grip
    // Leave the same recess at the frame and at every T junction.
    background: Rectangle {
        color: "#0d1013"
        Rectangle {
            anchors.centerIn: parent
            width: bar.across ? bar.width : 1; height: bar.across ? 1 : bar.height
            color: bar.visualFocus || drag.pressed ? "#ffbd5d" : drag.containsMouse ? "#939ba3" : "#181b1f"
        }
    }
    function localKeys() {
        return [["Divider","Resize panels","Arrow keys"],["Divider","Reset divider","Home"]]
    }
    Keys.onLeftPressed: shift(-12)
    Keys.onRightPressed: shift(12)
    Keys.onUpPressed: shift(-12)
    Keys.onDownPressed: shift(12)
    Keys.onPressed: event => { if (event.key === Qt.Key_Home) { reset(); event.accepted = true } }
    MouseArea {
        id: drag
        // The grab area extends over the panel lips, clear of the scroll thumb.
        anchors.centerIn: parent
        width: bar.across ? bar.width : 8
        height: bar.across ? 8 : bar.height
        hoverEnabled: true
        cursorShape: bar.across ? Qt.SplitVCursor : Qt.SplitHCursor
        function point(event) {
            const p = bar.mapToItem(bar.parent,event.x,event.y)
            return bar.across ? p.y : p.x
        }
        onPressed: event => { bar.origin = point(event); bar.forceActiveFocus(Qt.MouseFocusReason) }
        onPositionChanged: event => {
            if (!pressed) return
            const now = point(event)
            bar.shift(now-bar.origin)
            bar.origin = now
        }
        onDoubleClicked: bar.reset()
    }
}
