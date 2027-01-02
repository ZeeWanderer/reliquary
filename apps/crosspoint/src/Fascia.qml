pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: face
    required property Session session
    signal devices
    signal profiles
    signal guide
    signal settings
    signal routing
    signal maximize
    signal minimize
    readonly property int deviceX: channel.x
    readonly property alias deviceKey: channel
    readonly property int profileX: program.x
    readonly property int activeX: live.x
    readonly property int bank: Math.min(1050, width - (width < 1100 ? 524 : 558))
    height: 88
    TitleDrag {
        anchors.fill: parent
        onDoubleClicked: face.maximize()
    }
    Row {
        x: 47
        y: 27
        spacing: 4
        Emblem {
            scale: .84
        }
        Ink {
            height: 36
            text: "CROSSPOINT"
            font.letterSpacing: .7
            font.weight: Font.Black
            font.italic: true
            font.pixelSize: face.width < 1100 ? 19 : 23
        }
    }
    component Selector: NavigationKey {
        id: button
        required property string legend
        property bool readout: false
        height: 58
        y: 15
        Accessible.name: legend + ", " + text
        contentItem: Item {
            Column {
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 45
                spacing: 1
                Ink {
                    width: parent.width
                    stamp: true
                    objectName: button.objectName + "Legend"
                    text: button.legend
                    font.letterSpacing: button.width < 196 ? .5 : 1.7
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 8
                    font.pixelSize: 10
                    color: button.ivory ? "#625b4c" : "#c4cdd0"
                }
                Ink {
                    width: parent.width
                    text: button.text
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 12
                    font.pixelSize: 17
                    font.weight: Font.Black
                    color: button.readout ? "#acf6df" : button.ink
                }
            }
            Ink {
                anchors.right: parent.right
                anchors.rightMargin: 13
                anchors.verticalCenter: parent.verticalCenter
                text: "▾"
                font.pixelSize: 18
                color: button.ink
            }
        }
    }
    Selector {
        id: channel
        objectName: "devices"
        marks: face.session.marks("")
        hint: (face.session.selectedDevice.model && face.session.selectedDevice.name !== face.session.selectedDevice.model
            ? face.session.selectedDevice.name + " · " + face.session.selectedDevice.model + "\n" : "")
            + (face.session.selectedDevice.uid ? face.session.connectionLabel(face.session.selectedDevice) + "\n" : "")
            + "Choose a device · Ctrl+D\nNext or previous · Ctrl+PgDown or PgUp"
        x: Math.round((face.width - face.bank + (face.width < 1100 ? -68 : -32)) / 2)
        width: Math.floor(face.bank * .32)
        ivory: true
        legend: face.session.selectedDevice.provisional
              ? (face.session.selectedDevice.presence === "identifying" ? "Checking" : "Unidentified")
              : face.session.selectedDevice.presence === "receiverOnly" ? "Receiver only"
              : !face.session.selectedDevice.online && face.session.selectedDevice.uid ? "Offline"
              : face.session.deviceCount <= 1 ? face.session.selectedDevice.kind
              : (width < 220 ? "" : face.session.selectedDevice.kind + "   /   ") + face.session.deviceCount + " devices"
        text: face.session.selectedDevice.name
        onClicked: face.devices()
    }
    ProfileState {
        id: editingProfile
        session: face.session
        profileIndex: face.session.current
    }
    ProfileState {
        id: routedProfile
        session: face.session
        profileIndex: face.session.routeKnown ? face.session.host.titles.indexOf(face.session.host.active) : -1
    }
    Selector {
        id: program
        objectName: "profiles"
        marks: editingProfile.marks
        activityHint: editingProfile.activityHint
        customHint: editingProfile.customHint
        hint: "Edit Defaults, Desktop or a game without activating it · Ctrl+F" + (face.session.lockSummary ? "\nLocked across profiles\n" + face.session.lockSummary : "")
        x: channel.x + channel.width + 9
        width: Math.floor(face.bank * .36)
        legend: face.session.locked.length ? "Editing   ·   " + face.session.locked.length + (face.session.locked.length === 1 ? " lock" : " locks") : face.session.defaults ? "Editing   /   Shared" : face.session.customized ? (width < 218 ? "Editing  ·  " : "Editing   /   ") + face.session.fields.length + " custom" : width < 196 ? "Editing · Inherits" : "Editing   /   Inherits"
        text: face.session.profile.title
        onClicked: face.profiles()
    }
    Selector {
        id: live
        objectName: "routing"
        marks: routedProfile.marks
        activityHint: routedProfile.activityHint
        customHint: routedProfile.customHint
        hint: "Pin a profile or follow the foreground game."
        x: program.x + program.width + 9
        width: face.bank - channel.width - program.width
        readout: routedProfile.active
        legend: !face.session.routeKnown ? "Status" : transition.running ? "Now active" : face.session.host.activePinned ? "Pinned" : face.session.host.listening ? "Active   /   Auto" : "Active"
        text: face.session.routeLabel
        onClicked: face.routing()
        Timer {
            id: transition
            interval: 2100
        }
        Connections {
            target: face.session.host
            function onActiveProfileChanged() { transition.restart() }
        }
    }
    Row {
        x: parent.width - 266
        y: 25
        spacing: 4
        Cap {
            objectName: "undo"
            symbol: "↶"
            width: 34
            height: 39
            size: 19
            Accessible.name: "Undo"
            hint: face.session.undoHint + (enabled ? " · Ctrl+Z" : "")
            enabled: face.session.history.length > 0
            onClicked: face.session.undo()
        }
        Cap {
            objectName: "deviceGuide"
            symbol: "?"
            width: 34
            height: 39
            size: 19
            Accessible.name: "Device guide"
            ink: face.session.guidePosition === "done" ? "#edece5" : "#ffc48a"
            hint: (face.session.guidePosition && face.session.guidePosition !== "done" ? "Continue the " : "Open the ")
                  + face.session.guideProduct + " guide. Press F1 for the current controls."
            onClicked: face.guide()
        }
        Cap {
            objectName: "settings"
            symbol: "⚙"
            width: 34
            height: 39
            size: 20
            Accessible.name: "Settings"
            hint: "Settings · Ctrl+,"
            onClicked: face.settings()
        }
        WindowKeys {
            closeTarget: face.session.closeTarget
            onMinimize: face.minimize()
            onMaximize: face.maximize()
        }
    }
    Trim {
        x: 4
        y: 85
        width: parent.width - 8
    }
}
