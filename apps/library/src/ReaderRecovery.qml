pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: recovery
    objectName: "positionRecovery"
    required property var book
    required property Window reader
    required property var controls
    anchors.fill: parent
    visible: !!book.resumeWarning
    z: 10
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }
    PopoverSurface {
        anchors.centerIn: parent
        width: Math.min(366,parent.width-28)
        height: notice.implicitHeight + 92
        night: controls.night
        Text {
            id: notice
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: controls.ink
            font.pixelSize: 15
            text: book.resumeWarning + " Your saved position is unchanged. Continuing lets future turns update it."
        }
        Row {
            anchors { bottom: parent.bottom; bottomMargin: 12; horizontalCenter: parent.horizontalCenter }
            spacing: 8
            PopoverButton { width: 100; night: controls.night; text: "Close"; onClicked: reader.close() }
            PopoverButton {
                objectName: "acceptRecovery"
                width: 150
                night: controls.night
                text: "Continue here"
                onClicked: book.continueReading()
            }
        }
    }
}
