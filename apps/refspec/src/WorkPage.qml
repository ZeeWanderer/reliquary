pragma ComponentBehavior: Bound
import QtQuick
import "Commands.js" as Commands
import QtQuick.Templates as T
import "Actions.js" as Actions
import QtQuick.Layouts
import QtQuick.Controls.Basic as Controls

Item {
    id: page
    required property var work
    required property var browser
    readonly property bool locked: work.writing || work.scanning
    readonly property bool saved: work.section==="stashes"
    readonly property bool conflicts: !saved && work.files.some(f=>f.conflict)
    readonly property var visibleFiles: conflicts ? work.files.filter(f=>f.conflict || f.staged) : work.files
    readonly property int fileCount: new Set(visibleFiles.map(f=>f.path)).size
    readonly property var file: work.files[work.file] || ({})
    readonly property var entry: work.stashes[work.stash] || ({})
    readonly property bool resolving: !saved && !!file.conflict
    readonly property bool reviewHeld: !!resolution.item?.modified || (saved ? stashRail.scrolling : unstaged.reviewHeld) ||
                                       staged.reviewHeld || (comparing && diff.reviewHeld)
    Connections {
        target: page.work
        function onRefreshingPreview() {
            if (page.comparing) diff.pending=diff.anchor()
        }
    }
    readonly property bool comparing: !!file.path && !resolving
    readonly property bool focused: diff.expanded && comparing
    property real ratio: 0.25
    property real groups: 0.50
    property real compose: 0.27
    signal command(string verb)
    function position(index) {
        return conflicts ? visibleFiles.findIndex(f=>f.index===index) : index
    }
    function step(by) {
        const n=visibleFiles.length
        if (n) work.choose(visibleFiles[(position(Actions.fileIndex(work))+by+n)%n].index)
    }
    Panel {
        id: left
        width: page.focused ? 0 : Math.max(275,Math.round(parent.width*page.ratio))
        height: parent.height; visible: !page.focused
        titleBar: [
            Legend { x: 9; y: 8; text: page.saved ? "Stashes" : page.conflicts ? "Resolve" : "Changes" },
            Meter {
                objectName: "workPageCount"
                readonly property int shown: page.work.stashes.length
                anchors.right: parent.right; anchors.rightMargin: page.saved ? 93 : 49; anchors.verticalCenter: parent.verticalCenter
                backlight: page.work.stale ? Readout.Amber : Readout.Mint
                width: 98; height: 24
                text: !page.saved ? page.fileCount+(page.fileCount===1 ? " file" : " files") :
                      page.work.stashCount>shown ? shown+" of "+page.work.stashCount :
                      shown===500 && page.work.stashCount<0 ? "500 shown" : shown+" saved"
            },
            Key {
                objectName: "assumedPaths"; visible: !page.saved
                anchors.right: parent.right; anchors.rightMargin: 5; anchors.verticalCenter: parent.verticalCenter
                hint: "Assumed unchanged · review index flags"; symbol: "more"
                blocked: page.locked
                onClicked: page.work.prepare("hiddenPaths",{})
            },
            Key {
                objectName: "clearStashes"
                anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                visible: page.saved; text: "Clear…"
                available: !!page.work.stashes.length; blocked: page.locked
                onClicked: page.command("clearStash")
            }
        ]
        Item {
            id: upper
            width: parent.width
            readonly property real available: parent.height-composer.height-bottomGrip.height-groupGrip.height
            height: Math.round(available*page.groups)
            FileGroup {
                id: unstaged
                anchors.fill: parent; work: page.work; visible: !page.saved
                group: page.conflicts ? "conflicts" : "unstaged"
            }
            ListView {
                id: stashes
                objectName: "stashList"
                function localKeys() { return [["Stashes","Copy stash message",Commands.display("Ctrl+C")],["Stashes","Drop stash","Delete"]] }
                Keys.onPressed: event=>{
                    if (!page.entry.id || page.work.writing) return
                    if (event.matches(StandardKey.Copy)) page.browser.copyText(page.entry.title)
                    else if (event.key===Qt.Key_Delete) page.command("drop")
                    else if (event.key===Qt.Key_Up && currentIndex>0) page.work.chooseStash(currentIndex-1)
                    else if (event.key===Qt.Key_Down && currentIndex+1<count) page.work.chooseStash(currentIndex+1)
                    else return
                    event.accepted=true
                }
                visible: page.saved; anchors.fill: parent; clip: true; boundsBehavior: Flickable.StopAtBounds
                model: page.work.stashes; currentIndex: page.work.stash; keyNavigationEnabled: false
                delegate: Controls.AbstractButton {
                    id: stash
                    required property int index
                    required property var modelData
                    width: stashRail.rowWidth; height: 65
                    objectName: "stash-"+index
                    T.ContextMenu.onRequested: p=>{
                        const saved=stash.modelData
                        const target=stash.index
                        function apply(verb) {
                            if (page.work.stashes[target]?.id!==saved.id || page.work.writing) return
                            if (page.work.stash!==target) page.work.chooseStash(target)
                            page.command(verb)
                        }
                        page.Window.window.showMenu(stash,p,saved.title,[
                            Actions.item("Review stash",()=>page.work.chooseStash(target)),
                            Actions.item("Copy stash ID",()=>page.browser.copyText(saved.id)),
                            Actions.item("Copy message",()=>page.browser.copyText(saved.title),"Ctrl+C"),
                            Actions.item("Export patch…",()=>page.Window.window.saveRevision(saved.id,"",true)),
                            !page.work.writing && Actions.item("Branch from stash…",()=>apply("fromStash")),
                            !page.work.writing && Actions.item("Apply and keep…",()=>apply("apply"),"",true),
                            !page.work.writing && Actions.item("Pop stash…",()=>apply("pop")),
                            !page.work.writing && Actions.item("Drop stash…",()=>apply("drop"),"Delete",false,true)
                        ])
                    }
                    onClicked: { stashes.forceActiveFocus(); page.work.chooseStash(index) }
                    background: Rectangle {
                        color: stash.index===page.work.stash ? "#4c3b29" : stash.hovered ? "#30343a" : "#1c2025"
                        border.color: "#111619"
                    }
                    contentItem: Column {
                        leftPadding: 11; topPadding: 8; spacing: 7
                        Label { width: parent.width-20; text: "stash@{"+stash.index+"}   "+stash.modelData.age; mono: true; font.pixelSize: 12; color: "#ebb36a" }
                        Label { width: parent.width-20; text: stash.modelData.title; font.bold: true }
                    }
                }
            }
            Rail { id: stashRail; view: stashes; visible: page.saved }
            Label {
                anchors.centerIn: parent; color: "#acb9c4"
                visible: !page.saved && !page.work.busy && !page.work.error && !page.work.files.length
                text: "Working tree clean"
            }
        }
        Divider {
            id: groupGrip
            y: upper.height; width: parent.width; across: true
            onShift: by => page.groups=Math.max(0.28,Math.min(0.70,page.groups+by/upper.available))
            onReset: page.groups=0.5
        }
        FileGroup {
            id: staged
            anchors { top: groupGrip.bottom; bottom: bottomGrip.top; left: parent.left; right: parent.right }
            work: page.work; group: page.saved ? "saved" : "staged"
        }
        Divider {
            id: bottomGrip
            anchors.bottom: composer.top; width: parent.width; across: true; visible: !page.saved
            height: visible ? implicitHeight : 0
            onShift: by => page.compose=Math.max(0.18,Math.min(0.5,page.compose-by/parent.height))
            onReset: page.compose=0.27
        }
        ColumnLayout {
            id: composer
            anchors.bottom: parent.bottom; width: parent.width
            height: page.saved ? 0 : Math.max(143,Math.round(parent.height*page.compose))
            visible: !page.saved; spacing: 4
            RowLayout {
                Layout.fillWidth: true; Layout.leftMargin: 8; Layout.rightMargin: 6
                Label {
                    visible: !page.work.recovered
                    text: "COMMIT"; font.bold: true; color: "#b4c0cc"; font.pixelSize: 12
                }
                Meter {
                    Layout.preferredWidth: page.work.recovered ? 182 : 92
                    Layout.minimumWidth: 0
                    backlight: page.work.recovered ? Readout.Amber : Readout.Mint
                    text: page.work.recovered ? "HEAD changed · review draft" : staged.count+" staged"
                }
                Item { Layout.fillWidth: true }
                Meter {
                    objectName: "subjectMeter"
                    readonly property int length: page.work.draft.split("\n",1)[0].length
                    readonly property int limit: Number(page.work.prefs.subjectGuide ?? 72)
                    visible: limit>0
                    Layout.preferredWidth: 66
                    text: length+"/"+limit
                    backlight: length>limit ? Readout.Amber : Readout.Mint
                }
                Key {
                    id: templates
                    objectName: "messageTools"; symbol: "more"; hint: "Templates and commit types"
                    Layout.preferredHeight: 27; available: !page.work.recovered; blocked: page.locked
                    onClicked: {
                        const work=page.work
                        const insert=text=>{work.draft=text+work.draft;draft.editor.forceActiveFocus();draft.editor.cursorPosition=text.length}
                        const options=(work.prefs.templates || []).map(t=>Actions.item(t.label,()=>insert(t.message+(work.draft?"\n":""))))
                        const recent=work.messages()
                        if (recent.length) {
                            options.push(...recent.map((msg,i)=>Actions.item(msg.split("\n")[0],()=>insert(msg+(work.draft?"\n":"")),"",!i)))
                            options.push(Actions.item("Clear recent messages",()=>work.clearMessages(),"",false,true))
                        }
                        const types=String(work.prefs.conventional ?? "feat, fix, docs, test, refactor, chore").split(",").map(t=>t.trim()).filter(Boolean)
                        const prefixes=types.map((type,i)=>{
                            const config=work.prefs.commitTypes?.find(item=>item.type===type)
                            const label=type+": "+(config?.name || "…")
                            const option=Actions.item(label,()=>insert(type+": "+(config?.prefill || "")),"",!i)
                            option.detail=config?.description || ""
                            return option
                        })
                        templates.Window.window.showMenu(templates,Qt.point(0,height),"Commit message",
                            options.concat(prefixes,
                                [Actions.item("Edit templates…",()=>templates.Window.window.settings(true,"","Templates"),"",true)]))
                    }
                }
            }
            Editor {
                id: draft
                objectName: "draft"
                Layout.fillWidth: true; Layout.fillHeight: true; Layout.leftMargin: 8; Layout.rightMargin: 8
                placeholder: "Summary\n\nDescription"
                readOnly: page.work.writing || page.work.recovered
                Component.onCompleted: text=page.work.draft
                onTextChanged: if (text!==page.work.draft && visible && editor.activeFocus) page.work.draft=text
                Connections { target: page.work; function onDraftChanged() { if (draft.text!==page.work.draft) draft.text=page.work.draft } }
            }
            RowLayout {
                Layout.fillWidth: true; Layout.margins: 6; spacing: 4
                Key {
                    id: commitButton
                    objectName: "commit"
                    Layout.fillWidth: true; kind: Key.Primary
                    text: page.work.recovered ? "Use recovered draft" : "Commit staged"
                    blocked: page.locked
                    available: page.work.recovered || (!!staged.count && !page.conflicts && !page.work.operation && page.work.draft.trim().length>0)
                    onClicked: page.work.recovered ? page.work.acceptDraft() : page.work.run("commit")
                }
                Key {
                    objectName: "commitPush"; symbol: "up"; hint: "Commit staged and review push"
                    visible: !!page.browser.remotes.length && !!page.browser.headBranch
                    available: commitButton.available && !page.work.recovered; blocked: page.locked
                    onClicked: page.Window.window.commitAndPush()
                }
                Key {
                    objectName: "commitOptions"; symbol: "more"; hint: "Signing and empty commit…"
                    available: !page.work.recovered && !page.work.operation && !page.conflicts; blocked: page.locked
                    onClicked: page.command("commitOptions")
                }
                Key {
                    objectName: "amend"; text: "Amend"; available: !!page.browser.head && !page.work.recovered && !page.work.operation; blocked: page.locked
                    onClicked: page.command("amend")
                }
            }
        }
    }
    Divider {
        id: split
        x: left.width; height: parent.height; visible: left.visible; width: visible ? implicitWidth : 0
        onShift: by => page.ratio=Math.max(0.16,Math.min(0.45,(left.width+by)/page.width))
        onReset: page.ratio=0.25
    }
    Panel {
        anchors { left: split.right; right: parent.right; top: parent.top; bottom: parent.bottom }
        // Only a stash or an operation owns commands above the file comparison.
        headerVisible: page.saved ? !!page.entry.id : !!page.work.operation
        titleBar: RowLayout {
            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 6; spacing: 5
            Label {
                Layout.fillWidth: true; Layout.minimumWidth: 0; font.bold: true; elide: Text.ElideMiddle
                color: "#ffce86"
                text: page.saved ? page.entry.title || "Stashes" : page.work.operation+" in progress"+page.work.sequenceProgress
            }
            Repeater {
                model: page.saved ? ["apply","pop","drop"] : !page.work.operation ? [] :
                       page.work.operation==="merge" ? ["continue","abort"] : ["continue","skip","abort"]
                Key {
                    required property string modelData
                    objectName: "operation-"+modelData
                    text: ({"apply":"Apply and keep","pop":"Pop","drop":"Drop","continue":"Continue","skip":"Skip",
                            "abort":"Abort"})[modelData]
                    kind: modelData==="apply" || modelData==="continue" ? Key.Primary : Key.Danger
                    blocked: page.locked
                    available: (!page.saved || page.work.stash>=0) &&
                           !(modelData==="continue" && page.conflicts)
                    onClicked: page.command(modelData)
                }
            }
        }
        Column {
            anchors.centerIn: parent
            width: Math.max(0, parent.width-32)
            spacing: 12
            visible: !page.comparing && !page.resolving
            Label {
                objectName: "comparisonState"
                width: parent.width; horizontalAlignment: Text.AlignHCenter
                color: "#acb9c4"
                text: page.work.busy ? "Reading…" : page.work.error ? "Unable to load comparison" :
                      page.work.stale ? "Refresh to see changes  ·  F5" :
                      page.fileCount ? "Choose a file" : !page.saved ? "No changes to compare" :
                      page.entry.id ? "No files in this stash" : "No saved changes"
            }
            Key {
                readonly property bool retry: !!page.work.error || page.work.stale
                objectName: retry ? "retryComparison" : page.saved ? "emptyStashChanges" : "emptyChangesHistory"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !page.locked && !page.work.busy && (retry || (page.saved ? !page.work.stashes.length :
                         !page.fileCount && !page.work.operation && !!page.browser.head))
                text: retry ? "Refresh" : page.saved ? "View local changes" : "View history"
                hint: text+"   "+Commands.display(retry ? "F5" : page.saved ? "Alt+2" : "Alt+1")
                onClicked: page.command(retry ? "refresh" : page.saved ? "changes" : "dashboard")
            }
        }
        DiffPane {
            id: diff; objectName: "workDiff"
            anchors.fill: parent
            visible: page.comparing
            work: page.work; source: page.work
            filePosition: page.position(page.work.file)
            fileTotal: page.visibleFiles.length
            title: page.file.path || ""
            staged: !!page.file.staged
            localControls: !page.saved
            stageable: !page.saved && page.file.status==="M"
            leftName: page.saved ? "Base" : page.file.staged ? "HEAD" : "Index"
            rightName: page.saved ? "Stash" : page.file.staged ? "Index" :
                       page.file.status==="?" ? "Working tree · Untracked" : "Working tree"
            fileAction: page.saved || page.work.operation || page.resolving || page.file.staged || !page.file.path ?
                        "" : page.file.status==="?" ? "ignore" : "discard"
            onFileRequested: page.command(fileAction)
            onStepFile: by => page.step(by)
        }
        Loader {
            id: resolution
            anchors.fill: parent
            active: page.resolving
            enabled: page.work.pendingFile<0
            sourceComponent: Resolve {
                work: page.work; entry: page.file
                onCommand: action => page.command(action)
            }
        }
    }
}
