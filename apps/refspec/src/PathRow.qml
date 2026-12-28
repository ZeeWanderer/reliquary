pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Templates as T
import "Actions.js" as Actions
import QtQuick.Controls.Basic as Controls

Controls.AbstractButton {
    id: row
    required property var modelData
    required property int index
    required property var work
    required property bool chosen
    property string fileAction: ""
    property bool committed: false
    property int multi: 0
    property var selection: []
    signal applyMarked()
    objectName: "path-"+index
    function showActions(p) {
        const win=row.Window.window
        const browser=win.browser
        const target=modelData
        const i=target.index
        const name=target.name || target.path
        const local=!committed && work.section==="changes"
        const file=local && target.name && target.status!=="D"
        const saved=!committed && work.section==="stashes" && work.stashes[work.stash]
        const savedPath=!!saved && target.name && !work.writing
        const savedTarget=savedPath ? {id:saved.id,number:work.stash,path:target.name} : {}
        const selected=selection
        const verb=fileAction
        const id=committed && browser.commit.id
        const base=committed && (browser.comparisonBase || browser.commit.parents?.[browser.parentIndex])
        const restore=committed && !work.writing && !work.bare
        function execute(op) {
            if (work.writing || work.files[i]?.path!==target.path || work.files[i].staged!==target.staged) return
            if (Actions.fileIndex(work)!==i) work.choose(i)
            if (Actions.fileIndex(work)===i) win.command(op)
        }
        win.showMenu(row,p,target.path,[
            Actions.item("View changes",()=>row.clicked()),
            local && multi && !work.writing && Actions.item((verb==="stage" ? "Stage " : "Unstage ")+multi+" paths",()=>row.applyMarked(),"Space"),
            local && verb && !work.writing && Actions.item(verb==="stage" ? "Stage file" : "Unstage file",()=>work.run(verb,{file:i})),
            local && verb && selected.length && selected.every(t=>t.name) && !work.writing &&
                Actions.item(selected.length===1 ? "Stash file…" : "Stash "+selected.length+" files…",()=>win.stashPaths(selected)),
            savedPath && Actions.item("Apply saved change…",()=>work.prepare("stashFileApply",savedTarget)),
            savedPath && target.status!=="D" && Actions.item("Restore saved file…",()=>work.prepare("restoreFile",savedTarget),"",false,true),
            id && target.name && target.status!=="D" && Actions.item("Save revision file…",()=>win.saveRevision(id,target.name)),
            restore && id && target.name && target.status!=="D" &&
                Actions.item("Restore from commit…",()=>work.prepare("restoreFile",{path:target.name,id}),"",true,true),
            restore && base && target.previous && target.status!=="A" &&
                Actions.item(browser.comparisonBase ? "Restore from base…" : "Restore from parent…",
                    ()=>work.prepare("restoreFile",{path:target.previous,id:base,parent:browser.comparisonBase ? 0 : browser.parentIndex+1}),"",false,true),
            local && file && !work.writing && Actions.item("Git LFS…",()=>work.prepare("lfs",{path:target.name,tracked:target.status!=="?"}),"",true),
            file && Actions.item("Open in editor",()=>work.launch("editor",target.name)),
            file && Actions.item("Open containing folder",()=>work.launch("folder",target.name.slice(0,Math.max(0,target.name.lastIndexOf("/"))))),
            target.name && Actions.item("Follow renames",()=>{ win.command("dashboard"); browser.followFile(target.name,!committed) }),
            target.name && Actions.item("Path history",()=>{ win.command("dashboard"); browser.search("path",target.name) }),
            ...Actions.path(browser,name),
            ...(file ? win.objectActions("File",{file:target.name}) : []),
            local && !work.writing && target.conflict && Actions.item("Mark resolved…",()=>execute("resolved"),"",true),
            local && !work.writing && verb==="stage" && target.status==="?" && Actions.item("Ignore file…",()=>execute("ignore"),"",true),
            file && !work.writing && verb==="stage" && target.status==="M" &&
                Actions.item("Assume unchanged…",()=>work.prepare("hideFile",{path:target.name}),"",true,true),
            local && !work.writing && verb==="stage" && target.status==="?" &&
                Actions.item("Move untracked file to Trash…",()=>execute("trash"),"",true,true),
            local && !work.writing && verb==="stage" && target.status!=="?" && Actions.item("Discard changes…",()=>execute("discard"),"",true,true)
        ])
    }
    T.ContextMenu.onRequested: p=>showActions(p)
    Keys.onMenuPressed: showActions(Qt.point(30,height-3))
    readonly property string path: modelData.path
    readonly property string displayPath: {
        if (!work.prefs.shortFolders || path.includes(" → ")) return path
        const parts=path.split("/")
        return parts.length>2 ? parts.slice(0,-2).map(folder=>folder[0]).concat(parts.slice(-2)).join("/") : path
    }
    readonly property int cut: work.prefs.stackedPaths && !path.includes(" → ") ? displayPath.lastIndexOf("/") : -1
    readonly property bool partial: !!modelData.partial
    height: cut<0 ? Materials.pathHeight : 46
    padding: 0
    Accessible.name: path+(partial ? " · Partially staged" : "")
    Tip { shown: row.hovered || row.visualFocus; text: row.Accessible.name }
    background: Rectangle {
        color: row.chosen ? "#473727" : row.hovered || row.visualFocus ? "#363c43" : "#25292f"
        border.color: row.visualFocus ? "#ffd388" : row.chosen ? "#bd8b44" : "#171a1d"
    }
    contentItem: Item {
        Rectangle {
            x: 8; anchors.verticalCenter: parent.verticalCenter
            width: 19; height: 21; radius: 2; color: "#121719"
            Label {
                anchors.centerIn: parent
                text: row.modelData.status; mono: true; font.bold: true; font.pixelSize: 12
                color: text==="D" || text==="!" ? "#fc9e90" : text==="A" || text==="?" ? "#83d9b3" : "#ffbe57"
            }
        }
        Label {
            visible: row.partial; x: 32; height: parent.height
            text: "◐"; color: "#ffbc58"; font.pixelSize: 16
        }
        Column {
            x: row.partial ? 51 : 35; width: parent.width-x-(stage.visible ? 40 : 9)
            anchors.verticalCenter: parent.verticalCenter
            Label {
                objectName: "pathLabel"
                width: parent.width; text: row.displayPath.slice(row.cut+1); mono: true; font.pixelSize: 13
                elide: Text.ElideMiddle; color: row.chosen ? "#ffc270" : "#d0d8df"
            }
            Label {
                visible: row.cut>=0; width: parent.width; text: row.displayPath.slice(0,row.cut)
                color: "#a1acb6"; font.pixelSize: 12; elide: Text.ElideMiddle
            }
        }
        Key {
            id: stage
            objectName: row.fileAction+"Path-"+row.index
            visible: !!row.fileAction; blocked: row.work.writing || row.work.scanning
            width: 26; height: 27; x: parent.width-32; anchors.verticalCenter: parent.verticalCenter
            text: row.fileAction==="stage" ? "+" : "−"; hint: row.fileAction==="stage" ? "Stage file" : "Unstage file"

            onClicked: row.work.run(row.fileAction,{file:row.modelData.index})
        }
    }
}
