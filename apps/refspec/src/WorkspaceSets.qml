pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Controls

Controls.Popup {
    id: panel
    required property var browser
    required property var storage
    property var sets: []
    readonly property int selected: sets.findIndex(row=>row.name===name.text.trim())
    readonly property var entry: sets[selected]
    property string confirm: ""
    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(535,parent.width-36)
    height: Math.min(420,parent.height-32)
    modal: true; dim: false; focus: true; padding: 17
    background: PopupFrame {}
    onOpened: {
        try { sets=JSON.parse(storage.workspaces) } catch (_) { sets=[] }
        name.text=sets[0]?.name || ""
        name.forceActiveFocus()
        name.selectAll()
    }
    function apply(action) {
        if (selected>=0 && confirm!==action) { confirm=action; return }
        if (action==="Restore") {
            if (browser.openProjects(entry.paths,entry.active)) close()
            return
        }
        const next=sets.slice()
        if (action==="Remove") next.splice(selected,1)
        else {
            const row={name:name.text.trim(),paths:Array.from(browser.tabs),active:browser.current}
            if (selected<0) next.push(row)
            else next[selected]=row
        }
        storage.workspaces=JSON.stringify(next)
        sets=next
        if (action==="Remove") name.clear()
        confirm=""
    }
    contentItem: ColumnLayout {
        spacing: 9
        RowLayout {
            Legend { text: "Workspaces" }
            Item { Layout.fillWidth: true }
            Key { symbol: "close"; hint: "Close"; onClicked: panel.close() }
        }
        RowLayout {
            Field {
                id: name
                objectName: "workspaceName"
                Layout.fillWidth: true; search: false; placeholderText: "Name the open tabs"
                onTextChanged: panel.confirm=""
            }
            ChoiceKey {
                visible: panel.sets.length>0
                value: name.text; options: panel.sets.map(row=>row.name)
                onChosen: value=>name.text=value
            }
            Key {
                objectName: "saveWorkspace"
                enabled: !!name.text.trim() && panel.browser.current>=0
                text: panel.selected<0 ? "Save tabs" : panel.confirm==="Save" ? "Confirm" : "Update"
                onClicked: panel.apply("Save")
            }
        }
        Rectangle {
            Layout.fillHeight: true; Layout.fillWidth: true
            color: "#101417"; border.color: "#090c10"; radius: 4
            ListView {
                id: tabs
                anchors.fill: parent; anchors.margins: 2; clip: true
                model: panel.entry?.paths || panel.browser.tabs
                delegate: Label {
                    required property int index
                    required property string modelData
                    width: rail.rowWidth; height: 32; leftPadding: 10; rightPadding: 10
                    color: index===(panel.entry?.active ?? panel.browser.current) ? "#ffbd5e" : "#d2d8db"
                    text: modelData; elide: Text.ElideLeft
                }
            }
            Rail { id: rail; view: tabs }
        }
        RowLayout {
            Label {
                Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13
                text: panel.confirm==="Remove" ? "Remove this saved list?" : panel.confirm==="Save" ?
                      "Replace the saved list with the open tabs?" : panel.confirm==="Restore" ?
                      "Replace the open tabs with this list?" : panel.entry ? "Saved tabs" : "Open tabs"
            }
            Key {
                visible: panel.selected>=0; kind: Key.Danger
                text: panel.confirm==="Remove" ? "Confirm" : "Remove"
                onClicked: panel.apply("Remove")
            }
            Key {
                objectName: "restoreWorkspace"; kind: Key.Command
                enabled: panel.selected>=0 && !panel.browser.workspace.writing
                text: panel.confirm==="Restore" ? "Confirm" : "Restore"
                onClicked: panel.apply("Restore")
            }
        }
    }
}
