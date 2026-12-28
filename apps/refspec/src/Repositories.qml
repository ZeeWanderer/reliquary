pragma ComponentBehavior: Bound
import QtQuick
import "Commands.js" as Commands
import QtQuick.Templates as T
import "Actions.js" as Actions
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Controls.Basic as Controls
import Reliquary.Desktop

Panel {
    id: shelf
    required property var browser
    readonly property var catalog: browser.repositories
    readonly property var entries: visible ? catalog.entries : []
    readonly property var groups: {
        const paths=new Set()
        for (const entry of entries) {
            let parent=""
            for (const name of entry.group.split("/").filter(Boolean)) {
                parent=parent ? parent+"/"+name : name
                paths.add(parent)
            }
        }
        return Array.from(paths).sort()
    }
    function contains(parent,path) { return !parent || path===parent || path.startsWith(parent+"/") }
    function openGroup(name) {
        const paths=entries.filter(r=>contains(name,r.group)).map(r=>r.path)
        dismissed()
        browser.openProjects(paths,-1)
    }
    property string group: ""
    property string editing: ""
    property bool removing: false
    signal command(string action)
    signal dismissed()
    function focusSearch() { query.forceActiveFocus() }
    function begin() {
        editing=""
        group=""
        query.clear()
        query.forceActiveFocus()
    }
    function open(path) {
        const index=browser.tabs.indexOf(path)
        if (index>=0) browser.activate(index)
        else browser.open(path)
        dismissed()
    }
    function edit(row) {
        if (editing===row.path) { editing=""; query.forceActiveFocus(); return }
        editing=row.path
        removing=false
        groupName.text=row.group
        groupName.forceActiveFocus()
        groupName.selectAll()
    }
    function finish() {
        if (removing) catalog.forget(editing)
        else catalog.group(editing,groupName.text)
        editing=""
        query.forceActiveFocus()
    }
    onGroupsChanged: if (visible && !groups.includes(group)) group=""
    titleBar: RowLayout {
        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 9; spacing: 9
        Legend { text: "Repositories" }
        Label { text: shelf.entries.length; mono: true; color: "#b4b9c0"; font.pixelSize: 12 }
        Item { Layout.fillWidth: true }
        Field {
            id: query
            objectName: "repositorySearch"
            Layout.preferredWidth: Math.min(shelf.width*0.5,395)
            placeholderText: "Find by name, path or group"
            onTextEdited: shelf.editing=""
            onAccepted: if (list.currentIndex>=0) shelf.open(list.model[list.currentIndex].path)
            function localKeys() {
                return [["Repositories","Select a project","↑ / ↓"],["Repositories","Open selected project","Return"]]
            }
            Keys.onDownPressed: list.incrementCurrentIndex()
            Keys.onUpPressed: list.decrementCurrentIndex()
        }
        Key { visible: shelf.browser.current>=0; symbol: "close"; hint: "Close repositories"; onClicked: shelf.dismissed() }
    }

    Rectangle {
        id: left
        width: Math.min(210,shelf.width*0.25); color: "#202329"
        anchors { top: parent.top; bottom: footer.top }
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 10; spacing: 6
            Key {
                objectName: "openRepository"
                Layout.fillWidth: true; kind: Key.Command; text: "Open repository…"; hint: "Open repository  "+Commands.shortcut("open")
                onClicked: shelf.command("open")
            }
            Key { objectName: "cloneRepository"; Layout.fillWidth: true; text: "Clone…"; onClicked: shelf.command("clone") }
            Key { objectName: "initRepository"; Layout.fillWidth: true; text: "Create…"; onClicked: shelf.command("init") }
            Key {
                objectName: "scanRepositories"
                Layout.fillWidth: true; text: shelf.catalog.scanning ? "Cancel" : "Scan folder…"
                hint: shelf.catalog.scanning ? text : "Add repositories up to three folders deep"
                onClicked: shelf.catalog.scanning ? shelf.catalog.cancel() : picker.get().open()
            }
            Key { objectName: "welcomeTerminal"; Layout.fillWidth: true; text: "Open terminal"; hint: "Open terminal   "+Commands.shortcut("terminal"); onClicked: shelf.command("terminal") }
            PopupLoader {
                id: picker
                sourceComponent: FolderDialog {
                    objectName: "scanFolder"
                    parentWindow: shelf.Window.window
                    title: "Add repositories up to three folders deep"
                    onAccepted: { shelf.begin(); shelf.catalog.scan(selectedFolder) }
                }
            }
            Label {
                Layout.topMargin: 10; Layout.leftMargin: 6
                mono: true; font.pixelSize: 11; font.letterSpacing: 1.2; color: "#9ba5ae"; text: "GROUPS"
            }
            Item {
                Layout.fillHeight: true; Layout.fillWidth: true
                ListView {
                    id: groupList
                    anchors.fill: parent; clip: true
                    model: [""].concat(shelf.groups)
                    delegate: Controls.AbstractButton {
                        id: groupButton
                        required property string modelData
                        width: groupRail.rowWidth; height: 30; leftPadding: 8
                        objectName: "repoGroup-"+modelData
                        leftInset: 0
                        text: modelData ? "   ".repeat(modelData.split("/").length-1)+modelData.split("/").pop() : "All repositories"
                        T.ContextMenu.onRequested: point=>{
                            const name=modelData
                            shelf.Window.window.showMenu(groupButton,point,name || "All repositories",[
                                !shelf.browser.workspace.writing && Actions.item("Open group",()=>shelf.openGroup(name))
                            ])
                        }
                        readonly property bool chosen: modelData===shelf.group
                        background: Rectangle {
                            radius: 3; color: parent.chosen ? "#463622" : parent.hovered || parent.visualFocus ? "#353840" : "transparent"
                        }
                        contentItem: Label { text: parent.text; color: parent.chosen ? "#ffc370" : "#c1cad5" }
                        onClicked: { shelf.editing=""; shelf.group=modelData; query.forceActiveFocus() }
                    }
                }
                Rail { id: groupRail; view: groupList }
            }
        }
    }
    Rectangle {
        anchors { left: left.right; top: parent.top; bottom: footer.top; right: parent.right }
        color: "#12181b"
        ListView {
            id: list
            objectName: "repositoryList"
            anchors.fill: parent; anchors.margins: 3; clip: true
            model: {
                const term=query.text.trim().toLowerCase()
                const matches=shelf.entries.filter(r=>shelf.contains(shelf.group,r.group)
                    && (!term || r.path.toLowerCase().includes(term) || r.group.toLowerCase().includes(term)))
                return matches.filter(r=>r.pinned).concat(matches.filter(r=>!r.pinned))
            }
            onModelChanged: { currentIndex=model.length ? 0 : -1; positionViewAtBeginning() }
            delegate: Rectangle {
                id: row
                objectName: "repoRow-"+index
                required property var modelData
                required property int index
                T.ContextMenu.onRequested: p=>{
                    const entry=row.modelData
                    shelf.Window.window.showMenu(row,p,entry.path,[
                        Actions.item(row.opened ? "Switch to tab" : "Open repository",()=>shelf.open(entry.path)),
                        Actions.item(entry.pinned ? "Unpin repository" : "Pin repository",()=>shelf.catalog.pin(entry.path)),
                        !shelf.catalog.scanning && Actions.item("Refresh repository",()=>shelf.catalog.refresh(entry.path)),
                        Actions.item("Change group…",()=>shelf.edit(entry)),
                        Actions.item("Copy repository path",()=>shelf.browser.copyText(entry.path),"",true),
                        Actions.item("Remove from list…",()=>{
                            if (shelf.editing!==entry.path) shelf.edit(entry)
                            shelf.removing=true
                        },"",false,true)
                    ])
                }
                readonly property bool opened: shelf.browser.tabs.includes(modelData.path)
                width: listRail.rowWidth; height: 58
                color: go.hovered || go.visualFocus ? "#293136" :
                       (ListView.isCurrentItem && query.activeFocus) || shelf.editing===modelData.path ? "#332b21" :
                       index%2 ? "#171e22" : "#141a1e"
                Rectangle { height: 1; y: parent.height-1; width: parent.width; color: "#0f1416" }
                Controls.AbstractButton {
                    id: star
                    objectName: "pinRepository-"+row.index
                    width: 39; height: parent.height; hoverEnabled: true
                    Accessible.name: row.modelData.pinned ? "Unpin repository" : "Pin repository"
                    Tip { shown: star.hovered || star.visualFocus; text: star.Accessible.name }
                    contentItem: Label {
                        text: row.modelData.pinned ? "★" : "☆"; font.pixelSize: 19; horizontalAlignment: Text.AlignHCenter
                        color: row.modelData.pinned || star.hovered || star.visualFocus ? "#ffb953" : "#737e86"
                    }
                    onClicked: shelf.catalog.pin(row.modelData.path)
                }
                Controls.AbstractButton {
                    id: go
                    anchors { left: star.right; right: actions.left; top: parent.top; bottom: parent.bottom; rightMargin: 8 }
                    text: row.modelData.path; hoverEnabled: true
                    contentItem: ColumnLayout {
                        spacing: 1
                        RowLayout {
                            Layout.fillWidth: true; spacing: 10
                            Label {
                                Layout.fillWidth: true; font.weight: Font.Bold
                                text: go.text.split("/").pop() || "/"; color: "#e3e7eb"
                            }
                            Label {
                                text: row.modelData.group; Layout.maximumWidth: go.width*0.33
                                font.pixelSize: 12; color: "#a3b7c6"
                            }
                            Label { visible: row.opened; text: "OPEN"; mono: true; font.pixelSize: 11; color: "#76d6b6" }
                        }
                        Label { Layout.fillWidth: true; text: go.text; elide: Text.ElideLeft; color: "#99a6af"; font.pixelSize: 12 }
                    }
                    onClicked: shelf.open(text)
                }
                Key {
                    id: actions
                    objectName: "manageRepository-"+row.index
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter; rightMargin: 5 }
                    text: "•••"; hint: "Group or remove from list"
                    lit: shelf.editing===row.modelData.path
                    onClicked: shelf.edit(row.modelData)
                }
            }
        }
        Rail { id: listRail; view: list }
        Column {
            anchors.centerIn: parent; visible: !list.count; spacing: 14
            Image {
                visible: !shelf.entries.length
                anchors.horizontalCenter: parent.horizontalCenter; source: "qrc:/refspec.svg"; sourceSize: Qt.size(76,76)
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: shelf.entries.length ? "No matching repositories" : "Open a repository or drop a folder here"
                color: "#afbcc4"
            }
        }
    }
    Rectangle {
        id: footer
        anchors.bottom: parent.bottom; width: parent.width; height: visible ? 45 : 0; color: "#292d33"
        visible: !!shelf.editing || !!shelf.catalog.message
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 13; anchors.rightMargin: 8
            Label {
                Layout.fillWidth: true; elide: Text.ElideMiddle; font.pixelSize: 13; color: "#bec8d0"
                readonly property string destination: groupName.text.split("/").map(s=>s.trim()).filter(Boolean).join(" / ") || "Ungrouped"
                text: shelf.editing ? (shelf.removing ? "Remove from list only?   "+shelf.editing :
                      shelf.editing.split("/").pop()+"    →    "+destination)
                    : shelf.catalog.message
            }
            Key {
                objectName: "forgetRepository"; kind: Key.Danger
                visible: !!shelf.editing && !shelf.removing; text: "Remove…"
                onClicked: shelf.removing=true
            }
            Field {
                id: groupName
                objectName: "repositoryGroup"
                visible: !!shelf.editing && !shelf.removing; search: false
                Layout.preferredWidth: 193; placeholderText: "Group / subgroup"
                onAccepted: shelf.finish()
            }
            ChoiceKey {
                objectName: "chooseGroup"; visible: groupName.visible && shelf.groups.length>0
                value: groupName.text
                options: [""].concat(shelf.groups); emptyLabel: "No group"
                menuWidth: 230; hint: "Choose group"
                onChosen: value=>groupName.text=value
            }
            Key { visible: !!shelf.editing; text: "Cancel"; onClicked: { shelf.editing=""; query.forceActiveFocus() } }
            Key { objectName: "saveRepository"; kind: shelf.removing ? Key.Danger : Key.Primary; visible: !!shelf.editing; text: shelf.removing ? "Remove" : "Save group"; onClicked: shelf.finish() }
            Key {
                visible: !shelf.editing && !shelf.catalog.scanning
                symbol: "close"; hint: "Dismiss scan result"; onClicked: shelf.catalog.clearMessage()
            }
        }
    }
}
