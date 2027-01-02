pragma ComponentBehavior: Bound
import QtQuick

Well {
    id: pad
    required property MacroRecorder recorder
    objectName: "macroRecordPad"
    base: "#12282b"
    focusPolicy: Qt.NoFocus

    Rectangle {
        anchors.fill: parent
        anchors.margins: 12
        radius: 6
        color: "transparent"
        border.color: input.pressed ? "#88dcc7" : "#375554"
    }
    Column {
        anchors.centerIn: parent
        width: parent.width - 48
        spacing: 13
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 52
            height: 76
            radius: 26
            color: input.pressed ? "#305751" : "transparent"
            border.width: 2
            border.color: "#94eed8"
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 2
                height: 38
                color: parent.border.color
            }
            Rectangle {
                anchors.centerIn: parent
                width: parent.width
                height: 2
                color: parent.border.color
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 10
                width: 10
                height: 21
                radius: 5
                color: input.pressedButtons & Qt.MiddleButton ? "#ffbe87" : parent.border.color
            }
        }
        Ink {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: "Click or scroll here"
            font.pixelSize: 19
            display: true
        }
        Ink {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: "Hold keys and mouse buttons together.\nRelease them all to add the group."
            color: "#c1dfd8"
            wrapMode: Text.WordWrap
            lineHeight: 1.25
        }
    }
    MouseArea {
        id: input
        anchors.fill: parent
        focusPolicy: Qt.NoFocus
        enabled: pad.recorder.recording && pad.recorder.activeFocus
        acceptedButtons: Qt.AllButtons
        preventStealing: true
        function action(button) {
            switch (button) {
            case Qt.LeftButton: return "mouse:left";
            case Qt.RightButton: return "mouse:right";
            case Qt.MiddleButton: return "mouse:middle";
            case Qt.BackButton: return "mouse:back";
            case Qt.ForwardButton: return "mouse:forward";
            default: return "?";
            }
        }
        onPressed: event => pad.recorder.edge(action(event.button), true)
        onReleased: event => pad.recorder.edge(action(event.button), false)
        onCanceled: pad.recorder.stop()
        onWheel: event => pad.recorder.wheelInput(event)
    }
}
