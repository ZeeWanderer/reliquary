pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "Actions.js" as Actions

Panel {
    id: resolve
    required property var work
    required property var entry
    property real ratio: 0.45
    property bool base: false
    readonly property bool modified: !!work.conflict.editable && result.text!==work.conflict.result
    readonly property bool markers: /^(<<<<<<<|=======|>>>>>>>)( |$)/m.test(result.text)
    readonly property var block: {
        const match=/^<<<<<<<[^\n]*\n([\s\S]*?)^=======\n([\s\S]*?)^>>>>>>>[^\n]*(?:\n|$)/m.exec(result.text)
        if (!match) return null
        return {start:match.index,end:match.index+match[0].length,current:match[1].split(/^\|{7}[^\n]*\n/m)[0],incoming:match[2]}
    }
    property string beforeBlock: ""
    property string afterBlock: ""
    function chooseBlock(incoming,both=false) {
        const change=block
        if (!change) return
        const replacement=(incoming ? change.incoming : change.current)+(both ? incoming ? change.current : change.incoming : "")
        beforeBlock=result.text
        result.text=result.text.slice(0,change.start)+replacement+result.text.slice(change.end)
        afterBlock=result.text
        result.editor.cursorPosition=block ? block.start : change.start+replacement.length
    }
    signal command(string verb)
    titleBar: RowLayout {
        anchors.fill: parent; anchors.leftMargin: 6; anchors.rightMargin: 6
        Label { Layout.fillWidth: true; text: resolve.entry.path || ""; font.bold: true; elide: Text.ElideMiddle }
        Key { text: resolve.base ? "Show current" : "Show base"; onClicked: resolve.base=!resolve.base }
        Key { objectName: "externalMerge"; text: "External tool"; onClicked: resolve.command("mergetool") }
    }
    Item {
        anchors.fill: parent; visible: resolve.work.conflict.editable
        Row {
            id: inputs
            width: parent.width; height: parent.height*resolve.ratio; spacing: 6
            Repeater {
                model: 2
                Column {
                    id: side
                    required property int index
                    width: (inputs.width-6)/2; height: inputs.height
                    RowLayout {
                        width: parent.width; height: 42
                        Label {
                            Layout.fillWidth: true; leftPadding: 9; font.bold: true
                            readonly property string blob: side.index===1 ? resolve.work.conflict.theirsId : resolve.base ? "" : resolve.work.conflict.oursId
                            text: (side.index===1 ? (resolve.work.operation==="rebase" ? "Replayed · stage 3" : "Incoming · stage 3") :
                                resolve.base ? "Base · stage 1" : resolve.work.operation==="rebase" ? "Onto · stage 2" : "Current · stage 2")+(blob ? "  "+blob.slice(0,8) : "")
                            color: side.index===1 ? "#ffbb60" : "#91d0ed"
                        }
                        Key { text: "Use this file"; enabled: !resolve.work.writing; onClicked: result.text=source.text }
                    }
                    Editor {
                        id: source
                        width: parent.width; height: parent.height-43; readOnly: true; mono: true
                        text: (side.index===1 ? resolve.work.conflict.theirs : resolve.base ? resolve.work.conflict.base : resolve.work.conflict.ours) || ""
                    }
                }
            }
        }
        Divider {
            id: grip
            width: parent.width; y: inputs.height; across: true
            onShift: by => resolve.ratio=Math.max(0.28,Math.min(0.65,resolve.ratio+by/parent.height))
            onReset: resolve.ratio=0.45
        }
        RowLayout {
            id: actions
            y: grip.y+grip.height; height: 44; width: parent.width
            Label {
                Layout.fillWidth: true; leftPadding: 10; font.bold: true
                text: resolve.markers ? "Resolve markers" : result.text!==resolve.work.conflict.result ? "Unsaved result" : "Result"
                color: resolve.markers ? "#ffbc78" : "#79d7b1"
            }
            Key {
                visible: !!resolve.block
                text: resolve.width<665 ? "Use 2" : resolve.work.operation==="rebase" ? "Use onto" : "Use current"
                hint: "Take stage 2 for the first unresolved block"
                enabled: !resolve.work.writing; onClicked: resolve.chooseBlock(false)
            }
            Key {
                objectName: "acceptIncomingBlock"
                visible: !!resolve.block
                text: resolve.width<665 ? "Use 3" : resolve.work.operation==="rebase" ? "Use replayed" : "Use incoming"
                hint: "Take stage 3 for the first unresolved block"
                enabled: !resolve.work.writing; onClicked: resolve.chooseBlock(true)
            }
            Key {
                id: both
                objectName: "bothBlocks"; text: "Both ▾"; visible: !!resolve.block
                enabled: !resolve.work.writing
                onClicked: both.Window.window.showMenu(both,Qt.point(0,height),"Keep both blocks",[
                    Actions.item("Stage 2 then 3",()=>resolve.chooseBlock(false,true)),
                    Actions.item("Stage 3 then 2",()=>resolve.chooseBlock(true,true))
                ])
            }
            Key {
                objectName: "undoBlock"; visible: !!resolve.beforeBlock && result.text===resolve.afterBlock
                enabled: !resolve.work.writing
                text: "Undo"; hint: "Restore the last conflict block"
                onClicked: { result.text=resolve.beforeBlock; resolve.beforeBlock="" }
            }
            Key {
                text: "Save result"; kind: Key.Command; enabled: !resolve.work.writing
                onClicked: resolve.work.run("resolve",{message:result.text})
            }
            Key {
                text: "Mark resolved"; kind: Key.Primary
                enabled: !resolve.work.writing && !resolve.markers && result.text===resolve.work.conflict.result
                onClicked: resolve.command("resolved")
            }
        }
        Editor {
            id: result
            anchors { top: actions.bottom; left: parent.left; right: parent.right; bottom: parent.bottom }
            mono: true; readOnly: resolve.work.writing
            onTextChanged: if (resolve.visible && resolve.work.conflict.editable) resolve.work.editResolution(text)
            Connections {
                target: resolve.work
                function onPreviewChanged() {
                    const text=resolve.work.conflict.edit || ""
                    if (result.text!==text) { resolve.beforeBlock=""; result.text=text }
                }
            }
            Component.onCompleted: text=resolve.work.conflict.edit || ""
        }
    }
    Column {
        visible: !resolve.work.conflict.editable && !resolve.work.busy
        anchors.centerIn: parent; spacing: 15
        Label { text: resolve.work.summary || "Resolve externally, then review and stage the result." }
        Row {
            visible: resolve.work.conflict.wholeFile; spacing: 6
            Key { kind: resolve.work.conflict.oursPresent ? Key.Utility : Key.Danger; text: resolve.work.conflict.oursPresent ? "Use stage 2" : "Stage 2 · delete"; onClicked: resolve.command("ours") }
            Key { kind: resolve.work.conflict.theirsPresent ? Key.Utility : Key.Danger; text: resolve.work.conflict.theirsPresent ? "Use stage 3" : "Stage 3 · delete"; onClicked: resolve.command("theirs") }
        }
        Key { text: "Mark resolved"; kind: Key.Primary; onClicked: resolve.command("resolved") }
    }
}
