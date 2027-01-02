pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Dialogs as Native

Item {
    id: panel
    objectName: "ledSetup"
    required property var host
    required property string routeHint
    required property int profile
    required property string title
    required property string gameId
    readonly property bool steam: /^[1-9][0-9]{0,9}$/.test(gameId) && Number(gameId) <= 4294967295
    property double request: 0
    property bool manual: false
    property var report: ({state: "choosePrefix"})
    readonly property bool checked: report.state === "checked"
    readonly property bool matched: report.x64 === "found" || report.x86 === "found"

    function check(folder: url) {
        manual = folder.toString() !== ""
        request = host.requestLedCheck(profile, gameId, folder)
        report = {state: request ? "checking" : "unavailable"}
    }
    Component.onCompleted: if (steam) check("")
    Component.onDestruction: if (host && request) host.cancelLedCheck(request)
    Connections {
        target: panel.host
        function onLedCheckReady(id, result) {
            if (id !== panel.request) return
            panel.request = 0
            panel.report = result
        }
    }
    Native.FolderDialog {
        id: picker
        objectName: "ledPrefixDialog"
        title: "Choose the Wine prefix containing system.reg"
        onAccepted: panel.check(selectedFolder)
    }

    Ink {
        x: 20
        y: 13
        height: 43
        width: steamButton.x - x - 8
        text: "LED SDK  ·  " + panel.title
        font.pixelSize: 17
        font.weight: Font.Black
    }
    Cap {
        id: steamButton
        objectName: "ledCheckSteam"
        x: choose.x - width - 8
        y: 14
        width: visible ? 126 : 0
        height: 41
        text: "Check Steam"
        enabled: !panel.request
        visible: panel.steam
        hint: "Look in the default Proton prefix in this game's Steam library."
        onClicked: panel.check("")
    }
    Cap {
        id: choose
        objectName: "ledChoosePrefix"
        anchors.right: parent.right
        anchors.rightMargin: 19
        y: 14
        width: 149
        height: 41
        text: "Choose prefix…"
        hint: "Select the folder containing system.reg for this game."
        onClicked: picker.open()
    }
    Trim { x: 4; y: 68; width: parent.width - 8 }
    Ink {
        x: 20
        y: 79
        height: 22
        width: parent.width - 40
        stamp: true
        text: panel.manual ? "Selected Wine prefix" : panel.steam ? "Default Proton prefix" : "Wine prefix"
    }
    component Runtime: Item {
        required property string bits
        required property string status
        width: parent.width - 40
        height: 47
        Ink {
            height: parent.height
            width: 116
            text: parent.bits + "-bit game"
        }
        Ink {
            x: 128
            height: parent.height
            width: parent.width - x
            color: parent.status === "found" ? "#94eed8" : parent.status === "unsupported" ? "#bfc9d0" : "#ffb082"
            text: {
                switch (parent.status) {
                case "found": return "Registered DLL matches this architecture"
                case "wrongMachine": return "Registered DLL targets a different architecture"
                case "invalid": return "Invalid registration or DLL header"
                case "external": return "Outside the C: drive · file not checked"
                case "unchecked": return "Could not safely verify the registered file"
                case "notFound": return "Registered path not found · check spelling and case"
                case "unsupported": return "Unavailable in a 32-bit prefix"
                default: return "No runtime registered for this prefix"
                }
            }
        }
    }
    Column {
        visible: panel.checked
        x: 20
        y: 104
        width: parent.width
        Runtime { bits: "64"; status: panel.report.x64 ?? "" }
        Runtime { bits: "32"; status: panel.report.x86 ?? "" }
    }
    Ink {
        visible: !panel.checked
        x: 20
        width: parent.width - 40
        y: 104
        height: 94
        font.pixelSize: 17
        maximumLineCount: 2
        wrapMode: Text.WordWrap
        text: {
            switch (panel.report.state) {
            case "checking": return "Checking the runtime files…"
            case "choosePrefix": return "Choose the Wine prefix this game uses."
            case "notInstalled": return "No installed Steam game matches this profile."
            case "noPrefix": return "No prefix found. Proton creates one when you run a Windows game."
            case "noRegistry": return "This folder does not contain a Wine machine registry."
            case "unreadable": return "Could not verify this prefix. Check folder access and the registry format."
            default: return "Check unavailable. Retry or choose a local folder."
            }
        }
    }
    Ink {
        objectName: "ledNextStep"
        x: 20
        y: 201
        width: parent.width - 40
        height: 56
        font.pixelSize: 14
        color: "#c6d0d5"
        maximumLineCount: 2
        wrapMode: Text.WordWrap
        text: !panel.checked ? "For a custom prefix, choose the folder that contains system.reg and drive_c."
            : !panel.matched ? "Check that this is the game’s prefix and that it has a compatible Logitech LED SDK runtime for the game’s architecture."
            : !panel.host.gameLighting.enabled ? "Game lighting is paused. Return to Games and enable Allow game lighting before testing."
            : !panel.host.gameLighting.sdk ? "LED SDK is paused. Return to Games and enable Allow LED SDK before testing."
            : !panel.host.ledGames[panel.gameId] ? "Return to Games and allow LED SDK for this game. A matching file alone cannot confirm a connection."
            : panel.routeHint || "Choose Apply lighting on the keyboard and focus this game. Check for incoming updates in Settings → Games."
    }
}
