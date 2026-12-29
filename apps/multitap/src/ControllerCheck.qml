pragma ComponentBehavior: Bound
import QtQuick
import Multitap.Panel

Item {
    id: check
    required property Window host
    signal back()
    readonly property var pads: host.session.gamepad || {}
    readonly property var order: pads.order || []
    readonly property var displayOrder: {
        const rows = order.slice()
        if (pads.outputSlot > 0 && pads.outputSlot <= rows.length + 1)
            rows.splice(pads.outputSlot - 1, 0, {output: true, slot: pads.outputSlot})
        return rows
    }
    readonly property bool blocked: pads.live==="reorder" || pads.live==="recovering"
    readonly property bool canTest: !!pads.detected || !!pads.canCheck
    readonly property bool testing: !!pads.testing
    readonly property var result: pads.check?.complete ? pads.check : null
    readonly property string summary: pads.connectPads ? "The Xbox pad is first. Connect a pad and return to the game." :
        pads.monitor==="starting" ? "Waiting for the game and its Steam Input actions." :
        pads.monitor==="layout" ? "No active Steam Input actions yet. Check the slots below." :
        pads.monitor==="focus" ? "Focus the game to check input in Separate." :
        pads.monitor==="ready" ? "Listening for Steam Input actions. Numbers show Steam slots." :
        pads.canCheck && result ? "Steam Input activity in Separate. Numbers show Steam slots." :
        pads.canCheck && pads.issue ? pads.issue :
        pads.canCheck ? "Test Steam Input without sharing or changing controller order." :
        pads.firstPad && pads.live==="starting" ? "Checking the game and Proton controller support." :
        pads.firstPad && pads.live==="focus" ? "Focus the game to resume sharing." :
        pads.live==="recovering" ? "Input paused until Steam reports the same shared pad." :
        pads.live==="reorder" ? "Sharing paused. The Multitap pad needs Steam slot 1." :
        pads.live==="focus" ? "Focus the game to resume the virtual pad." :
        pads.live==="starting" ? "Waiting for the game window and virtual pad." :
        !pads.detected ? "The game disconnected. Return to Settings to check setup." :
        !pads.available ? "Last known order. Focus the game to resume input." :
        !order.length ? "Connect a controller and return to the game." :
        pads.enabled && (!pads.live || pads.firstPad) && !order[0].permitted ? "Sharing needs an allowed controller in the first slot." :
        (pads.enabled || testing) && !pads.ready ? "Waiting for the game’s Steam Input actions." :
        pads.firstPad && pads.contributors>1 && !pads.applied ? "Waiting for the game to read a shared action." :
        pads.driving ? "Controller "+pads.driving+" has player one." :
        pads.handoff ? "Return to the game to confirm control." :
        pads.active ? pads.contributors+" controllers are sharing one player." :
        pads.enabled && pads.contributors>1 ? "Waiting for the game to read shared input." :
        pads.enabled ? "Waiting for a second controller." : "Each controller plays separately."

    // Stop a check started here even if Back beats the helper's reply.
    property string startedFor: ""
    function test(start) {
        const game=start ? host.session.game : startedFor || host.session.game
        startedFor=start ? game : ""
        if (game===host.session.game && canTest)
            host.panel.command({action:"test-pads", game:game, enabled:start})
    }
    onVisibleChanged: if (!visible && startedFor) test(false)
    onTestingChanged: if (!testing) startedFor=""
    onPadsChanged: if (!canTest) startedFor=""

    Legend {
        x: 30; y: 68; text: "TEST CONTROLLERS"
        font.pixelSize: 12; font.letterSpacing: 1.35; font.weight: Font.Black; color: "#e1e1ec"
        style: Text.Sunken; styleColor: "#72000000"
    }
    Legend {
        anchors.right: parent.right; anchors.rightMargin: 32; y: 66
        font.pixelSize: 14; color: "#f0d4a0"; font.bold: true
        text: check.testing ? check.pads.remaining+" s left" : check.pads.build || ""
    }
    Recess {
        x: 26; y: 92; width: parent.width-52; height: parent.height-234; liningColor: "#24252e"
        ListView {
            id: list
            anchors.fill: parent; anchors.margins: 9
            clip: true; interactive: false
            model: check.displayOrder.length
            delegate: Item {
                id: row
                required property int index
                readonly property var pad: check.displayOrder[index] || {}
                readonly property string owner: pad.local ? "Host" : pad.player ?
                    check.host.people[pad.player-1]?.name || "Guest" : pad.known ? "Unmatched guest" : "Unknown controller"
                width: list.width-14; height: 40
                Legend {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    font.family: "Liberation Mono"; font.bold: true; color: "#c7b4f3"
                    objectName: "padSlot"+row.index
                    text: row.pad.gamepadSlot===0 ? "—" : row.pad.gamepadSlot===-1 ? "?" :
                          String(row.pad.gamepadSlot || row.pad.slot || row.index+1).padStart(2,"0")
                }
                RosterLine {
                    x: 48; width: parent.width-198; anchors.verticalCenter: parent.verticalCenter
                    color: "#f6f4ff"; font.bold: true
                    objectName: "padName"+row.index
                    text: row.pad.output ? "Multitap · Xbox 360" : row.owner + (row.pad.model ? " · "+row.pad.model : "") +
                          (row.pad.gamepadSlot===0 ? " · No slot" : row.pad.gamepadSlot===-1 ? " · Unverified" : "")
                }
                Legend {
                    anchors.right: light.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    color: row.pad.output ? "#c7b4f3" : !row.pad.permitted ? "#eeb389" : row.pad.seen ? "#a2f4c4" : "#cecedc"
                    font.pixelSize: 14
                    text: row.pad.output ? "Output" : !row.pad.permitted ? "Blocked" : row.pad.returned ? "Applied" : row.pad.seen ? "Detected" :
                        check.result ? ((row.pad.sampled ?? check.result.sampled) ? "No input" : "Untested") :
                        check.blocked || !check.pads.available ? "Paused" : check.testing ? "Listening" :
                        row.pad.contributing && check.pads.active ? "Shared" : "Separate"
                }
                Rectangle {
                    id: light
                    objectName: "padLight"+row.index
                    anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    width: 11; height: 11; radius: 5.5; antialiasing: true
                    border.color: row.pad.active ? "#d8ffe5" : "#101117"
                    color: row.pad.active ? "#9bffbc" : row.pad.seen ? "#499e7c" : "#191920"
                }
                Rectangle { y: 39; width: parent.width; height: 1; color: "#191920"; visible: row.index+1<list.count }
            }
        }
        ScrollGrip { anchors.fill: parent; view: list }
        Legend {
            visible: !list.count
            anchors.centerIn: parent; color: "#cecedc"
            text: check.pads.live==="recovering" ? "Waiting for Steam…" :
                  check.pads.canCheck && !check.testing && !check.result ? "Ready to test" : "No controllers"
        }
    }
    Legend {
        x: 34; y: parent.height-131; width: parent.width-68; color: "#f6f4ff"
        objectName: "padReceipt"
        font.pixelSize: 14; wrapMode: Text.WordWrap
        text: !check.pads.firstPad && check.result?.applied === false ? "No other pad changed player one’s input during the test." :
              check.result?.applied === true ? "The game read shared input during the test." :
              check.result?.applied === false ? "The game didn’t read shared input during the test." :
              check.summary
    }
    Legend {
        x: 34; y: parent.height-107; width: parent.width-68; color: "#cecedc"; font.pixelSize: 14
        objectName: "padResult"
        text: check.pads.live==="reorder" ? "If Steam hides it, use the launch option next time." :
            check.pads.live==="recovering" ? "Sharing will resume when the same pad is first again." :
            check.result ? (check.result.sampled ?
            "Last test · "+check.result.detected+" of "+check.result.sampled+" detected · "+check.result.peak+" at once" :
            "No actions seen. Focus the game and try an allowed controller.") :
            check.testing ? "Press a button on each allowed pad while the game is focused." :
            "The test reads activity without changing controls or permissions."
    }
    CaseKey {
        x: 34; centerY: parent.height-45; width: 95
        objectName: "orderBack"; text: "Back"; onClicked: check.back()
    }
    CaseKey {
        anchors.horizontalCenter: parent.horizontalCenter; centerY: parent.height-45; width: 168
        objectName: "testPads"; text: check.testing ? "Stop test" : "Test for 15 s"
        enabled: check.canTest && (!check.blocked || check.testing)
        face: "#b499ed"; ink: "#281f3e"
        onClicked: check.test(!check.testing)
    }
}
