pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Multitap.Panel
import Reliquary.Desktop

ApplicationWindow {
    id: prefs
    required property Window host
    required property var light
    readonly property var pads: host.session.gamepad
    readonly property bool installed: host.panel.launchOption.length>0
    objectName: "settingsWindow"
    title: "Multitap settings"
    flags: Qt.Window | Qt.FramelessWindowHint
    transientParent: host
    color: "transparent"; background: null
    width: 536; height: 412
    minimumWidth: 536; maximumWidth: 536
    minimumHeight: 412; maximumHeight: 412
    font: host.font
    palette: host.palette
    onClosing: {
        filter.popup.close()
        if (report.showing) report.item.close()
        copied.stop()
    }
    Shortcut {
        sequence: "Escape"
        enabled: !filter.popup.visible && !report.showing
        onActivated: prefs.close()
    }
    Housing {
        anchors.fill: parent; heading: "SETTINGS"; host: prefs
        onMinimize: prefs.showMinimized()
    }
    component LabelPrint: Legend {
        font.pixelSize: 12; font.letterSpacing: 1.35; font.weight: Font.Black; color: "#e1e1ec"
        style: Text.Sunken; styleColor: "#72000000"
    }
    LabelPrint { x: 30; y: 68; text: "FRIENDS" }
    Recess {
        x: 26; y: 92; width: parent.width-52; height: 68; liningColor: "#2b2c36"
        Legend {
            x: 18; anchors.verticalCenter: parent.verticalCenter
            text: "Show on startup"; font.pixelSize: 16; font.bold: true; color: "#f6f4ff"
        }
        Choice {
            id: filter
            objectName: "startupFilter"
            Accessible.name: "Friends on startup"
            width: 160; height: 33; anchors.right: parent.right; anchors.rightMargin: 16; y: 16
            model: ["All","Online","Favorites"]
            currentIndex: prefs.host.panel.startupFilter
            onActivated: prefs.host.panel.startupFilter=currentIndex
        }
    }
    LabelPrint { x: 30; y: 182; text: "CONTROLLER SHARING" }
    Recess {
        x: 26; y: 206; width: parent.width-52; height: 129; liningColor: "#2b2c36"
        RosterLine {
            x: 18; y: 15; width: parent.width-148
            color: "#faf9ff"; font.pixelSize: 16; font.weight: Font.Bold
            text: "The Wolf Among Us Remastered"
        }
        Rectangle {
            anchors.right: parent.right; anchors.rightMargin: 16; y: 14
            width: 107; height: 25; radius: 6
            color: "#141d20"; border.color: "#111418"
            Legend {
                objectName: "adapterStatus"
                anchors.centerIn: parent; font.pixelSize: 12; font.bold: true; font.family: "Liberation Mono"
                text: prefs.host.panel.demo?"DEMO":prefs.pads?.issue?"SKIPPED":prefs.pads?.available?"CONNECTED":
                      prefs.pads?.detected?"PAUSED":"IDLE"
                color: prefs.pads?.issue?"#ffbb86":prefs.pads?.available?"#a2f4c4":"#b0b4c2"
            }
        }
        Legend {
            x: 18; y: 42; width: parent.width-36
            text: !prefs.installed?"Rebuild Multitap to restore the launch helper.":
                  prefs.pads?.issue?prefs.pads.issue:
                  !prefs.pads?.detected?"Paste the launch option into this game’s properties in Steam.":
                  !prefs.pads.available?"Return to the game to resume controller input.":
                  prefs.pads.active?prefs.pads.contributors+" controllers are sharing one player.":
                  prefs.pads.enabled?"Waiting for a second controller.":"Each controller plays separately."
            color: "#cecedc"; font.pixelSize: 14; wrapMode: Text.WordWrap
        }
        Key {
            objectName: "copyLaunch"
            x: 18; y: 76; height: 32; width: 189; glyph: copied.running?"check":""
            enabled: prefs.installed
            face: "#b499ed"; ink: "#281f3e"
            text: copied.running?"Copied":"Copy launch option"
            onClicked: if (prefs.host.panel.copyLaunchOption()) copied.restart()
            Timer { id: copied; interval: 2000 }
        }
    }
    CaseKey {
        x: 34; centerY: 367; width: 126
        objectName: "diagnostics"; text: "Diagnostics"
        onClicked: report.get().open()
    }
    CaseKey {
        x: parent.width-129; centerY: 367; width: 95
        objectName: "done"; text: "Done"
        onClicked: prefs.close()
    }
    PopupLoader {
        id: report
        sourceComponent: CompatibilityReport { light: prefs.light; parent: prefs.contentItem }
    }
}
