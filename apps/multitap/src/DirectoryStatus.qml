pragma ComponentBehavior: Bound
import QtQuick

Column {
    id: status
    required property var host
    required property bool filtered
    readonly property var session: host.session
    readonly property bool closed: !!session.closed
    readonly property bool launchers: closed && host.panel.experimentalHosting
    signal pick()
    signal clearFilter()
    spacing: 12

    Legend {
        width: parent.width; height: 42; wrapMode: Text.WordWrap
        color: "#eceaf6"; font.pixelSize: 16; font.bold: true
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        text: status.closed?"Start Steam to see your friends":
              status.session.connected && status.host.panel.filtering?"Reading friends…":
              status.session.connected?"No matching friends":
              status.session.reason || status.session.waiting || "Waiting for Steam…"
    }
    Row {
        visible: !status.session.connected
        spacing: 12; anchors.horizontalCenter: parent.horizontalCenter
        Key {
            objectName: "openSteam"; text: "Open Steam"; width: 108
            visible: status.launchers
            face: "#b499ed"; ink: "#251e3b"
            onClicked: status.host.panel.launch("", "ordinary")
        }
        Key {
            objectName: "hostGame"; text: "Host a game…"; width: 117
            visible: status.launchers
            onClicked: status.pick()
        }
        Key {
            objectName: "retry"; text: "Retry"; glyph: "retry"; width: 88
            onClicked: status.host.panel.retry()
        }
    }
    Key {
        visible: !!status.session.connected && status.filtered
        anchors.horizontalCenter: parent.horizontalCenter
        text: "Clear filter"; onClicked: status.clearFilter()
    }
}
