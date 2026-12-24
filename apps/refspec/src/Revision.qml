pragma ComponentBehavior: Bound
import QtQuick
import "Commands.js" as Commands
import QtQuick.Templates as T
import "Actions.js" as Actions
import QtQuick.Controls.Basic as Controls
import QtQuick.Layouts

Controls.Popup {
    id: viewer
    required property var browser
    required property var host
    readonly property var revision: browser.revision
    readonly property string folder: revision.folder || ""
    readonly property string file: revision.file || ""
    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1400,host.width-66)
    height: Math.min(940,host.height-72)
    modal: true; focus: true; padding: 14
    property bool detached: false
    property bool blameFirst: false
    property string initialFile: ""
    onOpened: {
        if (initialFile) browser.readFile(initialFile,false)
        else browser.explore("")
    }
    onClosed: { findBar.visible=false; browser.dismissRevision() }
    Shortcut {
        sequence: "Ctrl+F"; enabled: viewer.visible && !!viewer.file && !viewer.host.menuVisible
        onActivated: viewer.beginFind()
    }
    function beginFind() {
        findBar.visible=true
        find.forceActiveFocus()
        find.selectAll()
    }
    function search(backwards) {
        const text=reader.text
        const term=find.text
        if (!term) return
        const literal=term.replace(/[.*+?^$(){}|[\]\\]/g,"\\$&")
        let pattern=regex.lit ? term : literal
        if (word.lit) pattern="\\b(?:"+pattern+")\\b"
        let expression
        try { expression=new RegExp(pattern,exact.lit ? "g" : "gi") }
        catch(e) { findBar.result="Invalid pattern"; return }
        const boundary=backwards ? reader.editor.selectionStart : reader.editor.selectionEnd
        let match,first,last,wanted
        while ((match=expression.exec(text))!==null) {
            if (!match[0].length) { expression.lastIndex++; continue }
            if (!first) first=match
            last=match
            if (backwards && match.index<boundary) wanted=match
            if (!backwards && match.index>=boundary) {wanted=match;break}
        }
        findBar.result=wanted ? "" : first ? "Wrapped" : "No match"
        if (!wanted) wanted=backwards ? last : first
        if (wanted) reader.editor.select(wanted.index,wanted.index+wanted[0].length)
    }
    Connections {
        target: viewer.browser
        function onRevisionChanged() {
            if (!viewer.visible || !viewer.revision.blame || !viewer.revision.line) return
            const revision=viewer.revision
            Qt.callLater(()=>{
                if (!viewer.visible || viewer.revision.id!==revision.id || viewer.revision.file!==revision.file) return
                const line=revision.line
                let p=0
                for (let i=1;i<line;++i) {
                    const next=reader.text.indexOf("\n",p)
                    if (next<0) break
                    p=next+1
                }
                reader.editor.cursorPosition=p
                reader.editor.forceActiveFocus()
            })
        }
        function onSelectionChanged() { if (viewer.visible) viewer.close() }
    }
    background: PopupFrame {}
    Controls.Overlay.modal: Rectangle { color: "#8c090d10" }
    contentItem: ColumnLayout {
        RowLayout {
            Legend { text: viewer.blameFirst ? "Blame" : "Revision" }
            Label { mono: true; text: (viewer.revision.id || viewer.host.commit.id || "").slice(0,12); color: "#ffbc62" }
            Label { Layout.fillWidth: true; text: viewer.revision.back ? "Previous attribution" : viewer.host.commit.subject || "" }
            Key {
                objectName: "detachFiles"; visible: !viewer.detached; symbol: "open"; hint: "Open files in a separate window"
                onClicked: {
                    viewer.host.inspect(viewer.browser.commit,false,true,viewer.file)
                    viewer.close()
                }
            }
            Key { text: "Close"; onClicked: viewer.close() }
        }
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            ColumnLayout {
                Layout.preferredWidth: Math.max(220,viewer.width*0.25)
                Layout.fillHeight: true
                RowLayout {
                    Key {
                        symbol: "prev"; enabled: !!viewer.folder; hint: "Parent directory"
                        onClicked: viewer.browser.explore(viewer.folder.split("/").slice(0,-1).join("/"))
                    }
                    ChoiceKey {
                        objectName: "revisionFolder"; fullWidth: true; Layout.fillWidth: true
                        value: "/"+viewer.folder
                        options: ["/"].concat(viewer.folder.split("/").filter(Boolean).map((p,i,a)=>"/"+a.slice(0,i+1).join("/")))
                        hint: "Jump to an ancestor directory"
                        onChosen: v=>viewer.browser.explore(v.slice(1))
                    }
                }
                Rectangle {
                    color: "#101516"; Layout.fillWidth: true; Layout.fillHeight: true
                    ListView {
                        id: entries
                        anchors.fill: parent; clip: true; boundsBehavior: Flickable.StopAtBounds
                        model: viewer.revision.items || []
                        delegate: Controls.AbstractButton {
                            id: row
                            objectName: "treeFile-"+modelData.path
                            required property var modelData
                            width: entryRail.rowWidth; height: 32
                            enabled: modelData.available
                            T.ContextMenu.onRequested: p=>{
                                const target=row.modelData
                                const id=viewer.host.commit.id, work=viewer.browser.workspace
                                viewer.host.showMenu(row,p,target.name,[
                                    !target.tree && Actions.item("Save revision file…",()=>viewer.host.saveRevision(id,target.path)),
                                    !target.tree && Actions.item("Open read-only copy",()=>viewer.browser.saveRevision(work.root,id,target.path,"",true)),
                                    !target.tree && !work.bare && !work.writing && Actions.item("Restore working file…",()=>{
                                        viewer.close()
                                        work.prepare("restoreFile",{path:target.path,id})
                                    },"",false,true),
                                    Actions.item(target.tree ? "Open folder" : "Show file",()=>row.clicked()),
                                    !target.tree && Actions.item("Blame",()=>viewer.browser.readFile(target.path,true)),
                                    !target.tree && !viewer.detached && Actions.item("Follow renames",()=>{ viewer.browser.followFile(target.path); viewer.close() }),
                                    !viewer.detached && Actions.item("Path history",()=>{ viewer.browser.search("path",target.path); viewer.close() }),
                                    ...Actions.path(viewer.browser,target.path)
                                ])
                            }
                            contentItem: Label {
                                leftPadding: 10; text: (row.modelData.tree ? "▸   " : "    ")+row.modelData.name
                                color: !row.enabled ? "#858992" : row.modelData.tree ? "#edc27b" : "#e2e7ed"
                                elide: Text.ElideMiddle
                            }
                            background: Rectangle {
                                color: viewer.file===row.modelData.path ? "#503d27" : row.hovered ? "#28323a" : "transparent"
                            }
                            onClicked: modelData.tree ? viewer.browser.explore(modelData.path) : viewer.browser.readFile(modelData.path,viewer.blameFirst)
                        }
                    }
                    Rail { id: entryRail; view: entries }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true
                RowLayout {
                    Label { Layout.fillWidth: true; text: viewer.file || "Select a file"; elide: Text.ElideLeft }
                    Key { symbol: "search"; hint: "Find in file   "+Commands.display("Ctrl+F"); enabled: !!viewer.file; onClicked: viewer.beginFind() }
                    Key {
                        objectName: "previousBlame"; text: "Earlier"; visible: !!viewer.revision.blame
                        hint: "Show blame before the change to this line"
                        enabled: !viewer.browser.busy
                        onClicked: viewer.browser.followBlame(reader.text.slice(0,reader.editor.cursorPosition).split("\n").length,false)
                    }
                    Key {
                        objectName: "backBlame"; text: "Back"; visible: !!viewer.revision.back
                        enabled: !viewer.browser.busy
                        onClicked: viewer.browser.followBlame(1,true)
                    }
                    Key {
                        text: "Blame"; visible: !viewer.revision.back; lit: !!viewer.revision.blame; enabled: !!viewer.file
                        onClicked: viewer.browser.readFile(viewer.file,!lit)
                    }
                    Key {
                        objectName: "followRenames"; text: "Follow renames"; visible: !viewer.detached
                        enabled: !!viewer.file; onClicked: { viewer.browser.followFile(viewer.file); viewer.close() }
                    }
                    Key {
                        text: "Path history"; visible: !viewer.detached; enabled: !!viewer.file
                        onClicked: { viewer.browser.search("path",viewer.file); viewer.close() }
                    }
                }
                RowLayout {
                    id: findBar
                    visible: false; Layout.fillWidth: true
                    property string result: ""
                    Field {
                        id: find
                        objectName: "findRevision"; Layout.fillWidth: true
                        placeholderText: "Find in file"
                        onTextChanged: findBar.result=""
                        onAccepted: viewer.search(false)
                        Keys.onEscapePressed: {findBar.visible=false;reader.editor.forceActiveFocus()}
                    }
                    Label { text: findBar.result; color: "#e9be89"; visible: !!text }
                    Key { id: exact; lit: false; text: "Aa"; hint: "Match case"; onClicked: lit=!lit }
                    Key { id: word; lit: false; text: "Word"; hint: "Whole words"; onClicked: lit=!lit }
                    Key { id: regex; lit: false; text: ".*"; hint: "Regular expression"; onClicked: lit=!lit }
                    Key { symbol: "up"; hint: "Previous occurrence"; onClicked: viewer.search(true) }
                    Key { symbol: "down"; hint: "Next occurrence"; onClicked: viewer.search(false) }
                    Key { symbol: "close"; hint: "Close search"; onClicked: findBar.visible=false }
                }
                Editor {
                    id: reader
                    objectName: "revisionReader"
                    Layout.fillWidth: true; Layout.fillHeight: true
                    readOnly: true; mono: true; text: viewer.revision.content || ""
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: viewer.browser.error || (viewer.browser.busy ? "Reading…" : "Read-only revision")
            color: viewer.browser.error ? "#ffb595" : "#b4c2ce"; font.pixelSize: 12
        }
    }
}
