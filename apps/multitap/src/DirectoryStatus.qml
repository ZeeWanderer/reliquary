pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Column {
    id: status
    required property var host
    required property bool filtered
    readonly property var session: host.session
    readonly property bool closed: !!session.closed
    signal pick()
    signal clearFilter()
    spacing: 12

    Legend {
        width: parent.width; wrapMode: Text.WordWrap; color: "#eceaf6"; font.pixelSize: 16; font.bold: true
        horizontalAlignment: Text.AlignHCenter
        text: status.closed?"Start Steam to see your friends":status.session.connected?"No matching friends":
              status.session.reason || status.session.waiting || "Connecting to Steam…"
    }
    Row {
        anchors.horizontalCenter: parent.horizontalCenter; spacing: 12
        visible: status.closed
        Key {
            objectName: "openSteam"; text: "Open Steam"; width: 104
            face: "#b499ed"; ink: "#251e3b"
            onClicked: status.host.panel.launch("", "ordinary")
        }
        Key { objectName: "hostGame"; text: "Host a game…"; width: 117; onClicked: status.pick() }
    }
    Item {
        visible: status.closed; width: 260; height: 16
        anchors.horizontalCenter: parent.horizontalCenter
        Rectangle { y: 11; width: parent.width; height: 2; color: "#464651"
            Rectangle { width: parent.width; height: 1; color: "#17171f" }
        }
    }
    Legend {
        visible: !!status.session.waiting && !status.session.reason
        anchors.horizontalCenter: parent.horizontalCenter
        text: "The friend list will return when Steam is ready."
        color: "#c5c3d1"; font.pixelSize: 13
    }
    Row {
        visible: !status.session.connected
        spacing: 10; anchors.horizontalCenter: parent.horizontalCenter
        Legend {
            visible: status.closed; text: "Already started Steam?"
            anchors.verticalCenter: parent.verticalCenter
            color: "#c5c3d1"; font.pixelSize: 13
        }
        Key { objectName: "retry"; text: "Retry"; glyph: "retry"; width: 80; height: 29; size: 13
            onClicked: status.host.panel.retry()
        }
    }
    Key {
        visible: !!status.session.connected && status.filtered
        anchors.horizontalCenter: parent.horizontalCenter
        text: "Clear filter"; onClicked: status.clearFilter()
    }
}
