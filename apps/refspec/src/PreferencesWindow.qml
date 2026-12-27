pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import Reliquary.Desktop
import "Commands.js" as Commands
import "Materials.js" as Materials

RefspecWindow {
    id: panel
    readonly property var controller: panel
    objectName: "settingsWindow"
    required property var work
    required property var host
    property string project: ""
    property bool local: false
    property var baseline: ({})
    property var defaults: ({})
    property var overrides: ({})
    property bool stale: false
    property bool saving: false
    property int inspection: -1
    property var programs: ({})
    function refreshPrograms() {
        if (!toolCheck) return
        inspection=-1
        programs={}
        if (visible && section==="Tools") toolCheck.restart()
        else toolCheck.stop()
    }
    // Program resolution may traverse remote PATH entries. Debounce edits
    // and never let a previous lookup describe a different draft.
    Timer {
        id: toolCheck; interval: 100
        onTriggered: panel.inspection=panel.work.inspectPrograms(panel.values)
    }
    onValuesChanged: refreshPrograms()
    onVisibleChanged: {
        if (!visible) saving=false
        refreshPrograms()
    }
    FinishPreview { id: audit }
    property alias profileRequest: audit.request
    property string imported: ""
    readonly property var preview: Materials.shell(values)
    readonly property string contrast: {
        const base="#1b1f24"
        for (const key of ["Window","Diff.AddedBG","Diff.DeletedBG"]) {
            if (preview[key] && audit.lightContrast(preview.FG1,preview[key],base)<4.5)
                return "Low contrast between text and "+key+". Adjust the theme or reset the import."
        }
        if (audit.lightContrast(preview.FG1,preview.Toolbar,base)<3)
            return "Toolbar too bright for its labels. Adjust the theme or reset the import."
        return ""
    }
    // An existing import remains usable. Flag risky combinations separately
    // from the legacy save gate and show the same comment ink as highlight.cpp.
    readonly property string themeWarning: {
        if (contrast || !values.themeOverrides) return ""
        const base="#1b1f24"
        for (const key of ["Diff.AddedBG","Diff.DeletedBG"]) {
            if (preview[key] && audit.contrast("#97a1b0",preview[key],base)<4.5)
                return "Muted code may be hard to read on "+key+". Check the syntax theme."
        }
        if (preview.graph.some(color => audit.contrast(color,preview.Window,base)<3))
            return "Some graph lanes may be hard to see against the history background."
        return ""
    }
    function importFile(kind,path) {
        invalid=""
        imported=""
        profileRequest=work.loadProfile(kind,path)
    }
    Connections {
        target: panel.work
        function onProgramsReady(ticket,data) {
            if (panel.inspection===ticket) panel.programs=data
        }
        function onSettingsSaved(stale,problem) {
            if (!panel.saving) return
            panel.saving=false
            panel.invalid=problem
            panel.stale=stale
            if (!stale && !problem) panel.close()
        }
        function onProfileReady(ticket,data) {
            if (!panel.visible || !audit.take(ticket)) return
            if (data.error) { panel.invalid=data.error; return }
            if (data.commitTypes) {
                panel.change("conventional",data.conventional)
                panel.change("commitTypes",data.commitTypes)
            } else panel.change("themeOverrides",data.themeOverrides)
            panel.imported=data.commitTypes ? data.commitTypes.length+" types loaded" : "Theme loaded"+(data.ignored?.length ? " · Ignored "+data.ignored.join(", ") : "")
        }
    }
    onLocalChanged: { profileRequest=-1; imported=""; invalid="" }
    property bool picking: false
    readonly property bool reviewing: saving || !!git.item?.saving || !!git.item?.review || !!collection.item?.sharing
    readonly property var values: local ? Object.assign({},defaults,overrides) : defaults
    property string section: "Comparison"
    readonly property var sections: ["General","Appearance","Comparison","Git","Tools","Templates","Issue links","Actions","Toolbar"]
    function editAction(uid,repository) {
        if (!visible) present(repository,"","Actions")
        if (project!==work.root || local!==repository || reviewing) {
            invalid="Save or cancel the current Settings draft before switching the action scope."
            requestActivate()
            return
        }
        section="Actions"
        if (collection.item) collection.item.selectAction(uid)
        raise()
        requestActivate()
    }
    readonly property var terminals: work.terminalPresets()
    readonly property string terminalPreset: terminals.find(t=>t.program===values.terminal &&
        t.arguments===(values.terminalArgs || ""))?.name || (values.terminal ? "Custom" : "Automatic")
    readonly property string mergeMode: values.mergeMode || (values.mergeProgram ? "Custom" : "Git")
    function editorModes() { return work.editorModes(values.editor || work.options.editors?.[0] || "") }
    function terminalCommand() {
        return programs.terminal || {program:values.terminal || "",arguments:values.terminalArgs || ""}
    }
    function chooseTool(key,value) {
        if (key==="terminalPreset") {
            if (value==="Custom") {
                const command=terminalCommand()
                change("terminal",values.terminal || command.program)
                change("terminalArgs",command.arguments)
                return
            }
            const preset=terminals.find(t=>t.name===value)
            change("terminal",preset?.program || "")
            change("terminalArgs",preset?.arguments || "")
            return
        }
        if (key==="terminal" && (!value || !values.terminal)) change("terminalArgs","")
        change(key,key==="pullMethod" ? Commands.pullId(value) : value)
        if (key==="editor" && !editorModes().includes(values.editorMode)) change("editorMode","Default")
    }
    readonly property var collections: ({"Actions":"actions","Templates":"templates","Issue links":"issues"})
    readonly property var fields: ({
        "Appearance":[
            {key:"finish",label:"Cabinet finish",options:["Graphite","Blue steel","Bronze"],fallback:"Graphite"},
            {key:"uiFont",label:"Interface font",choice:"fonts",fallback:Materials.uiFont},
            {key:"uiSize",label:"Interface size (12–16 px)",fallback:14},
            {key:"fixedTabs",label:"Fixed-width project tabs",toggle:true},
            {key:"hideRails",label:"Hide idle scroll bars",toggle:false}
        ],
        "General":[
            {key:"modulePolicy",label:"Submodules after checkout",options:["Manual","Ask","Update"],fallback:"Manual",localOnly:true},
            {key:"nestedModules",label:"Include nested submodules",toggle:false,localOnly:true},
            {key:"openFirstChange",label:"Show first changed file",toggle:false},
            {key:"shortFolders",label:"Abbreviate folder names",toggle:false},
            {key:"cloneDir",label:"Clone directory",folder:true},
            {key:"openChanges",label:"Start on Local Changes",toggle:false},
            {key:"authorMarks",label:"GitHub-style author avatars",toggle:false},
            {key:"showTags",label:"Show tags in history",toggle:true},
            {key:"compactRefs",label:"Compact matching remotes",toggle:true},
            {key:"timeStyle",label:"History dates",fallback:"Date",options:["Date","Date and time","Relative","Regional"]},
            {key:"region",label:"Regional date locale",choice:"locales"},
            {key:"clock12",label:"12-hour clock",toggle:false},
            {key:"subjectGuide",label:"Commit subject guide",fallback:72},
            {key:"conventional",label:"Commit types",fallback:"feat, fix, docs, test, refactor, chore"},
            {key:"pullMethod",label:"Default pull strategy",options:Commands.pullChoices()},
            {key:"fetchRemote",label:"Preferred fetch remote",options:remoteNames,localOnly:true},
            {key:"noTags",label:"Skip tags on fetch",toggle:false}
        ],
        "Comparison":[
            {key:"stackedPaths",label:"Stack filenames above folders",toggle:false},
            {key:"split",label:"Prefer split diffs",toggle:true},
            {key:"colors",label:"Syntax highlighting",toggle:true},
            {key:"theme",label:"Color theme",choice:"themes",fallback:"Atom One Dark"},
            {key:"syntax",label:"Language",choice:"languages"},
            {key:"codeFont",label:"Code font",choice:"fonts",fallback:Materials.codeFont},
            {key:"tabWidth",label:"Tab width (spaces)",fallback:4},
            {key:"fontSize",label:"Code size (10–25 px)",fallback:13},
            {key:"contextLines",label:"Lines of context",fallback:3},
            {key:"marks",label:"Show whitespace",toggle:false},
            {key:"ignoreCR",label:"Ignore CR at line ends",toggle:false},
            {key:"ignoreSpaces",label:"Ignore whitespace changes",toggle:false},
            {key:"fullText",label:"Show entire file",toggle:false}
        ],
        "Tools":[
            {key:"gitProgram",label:"Git executable (restart)",file:true,globalOnly:true},
            {key:"editor",label:"Editor",choice:"editors",file:true},
            {key:"editorMode",label:"Open editor",options:[],fallback:"Default"},
            {key:"terminalPreset",label:"Terminal preset",options:["Automatic",...terminals.map(t=>t.name),"Custom"]},
            {key:"terminal",label:"Terminal",file:true,optionsList:terminals.map(t=>t.program)},
            {key:"terminalArgs",label:"Terminal arguments"},
            {key:"difftool",label:"Two-file diff program",file:true},
            {key:"diffArgs",label:"Diff arguments  {left} {right}"},
            {key:"mergeMode",label:"Resolve conflicts with",options:["Git","Custom"]},
            {key:"mergetool",label:"Git merge tool name"},
            {key:"mergeProgram",label:"Custom merger",file:true},
            {key:"mergeArgs",label:"Merge arguments",fallback:"{local} {base} {remote} {merged}"}
        ]
    })[section]?.filter(row=>local ? !row.globalOnly : !row.localOnly) || []
    property string webRemote: ""
    property string invalid: ""
    readonly property var remoteNames: host.browser.tabs[host.browser.current]===project ? host.browser.remotes : Object.keys(values.webBases || {})
    function webChange(value) {
        const bases=Object.assign({},values.webBases || {})
        if (value.trim()) bases[webRemote]=value.trim()
        else delete bases[webRemote]
        change("webBases",bases)
    }
    title: "Settings — Refspec"
    modality: Qt.NonModal
    transientParent: host
    minimumWidth: 645; minimumHeight: 430
    titleContent: Legend { anchors.verticalCenter: parent.verticalCenter; text: "Settings" }
    property bool positioned: false
    function present(repo=false,remote="",category="") {
        if (!visible) {
            project=work.root
            local=repo && !!project
            section=category || (remote ? "Tools" : "Comparison")
            webRemote=remote || host.browser.remotes[0] || ""
            invalid=""
            reload()
            work.loadOptions()
            if (!positioned) {
                positioned=true
                placement.open(panel,host.rememberWindow ? "settings" : "",Qt.size(835,715))
            } else show()
            general.forceActiveFocus()
        } else if (visibility===Window.Minimized) {
            if (placement.fullscreen) showFullScreen()
            else if (placement.maximized) showMaximized()
            else showNormal()
        }
        raise()
        requestActivate()
    }
    function reload() {
        profileRequest=-1; imported=""; invalid=""
        baseline=work.preferenceSnapshot(project)
        defaults=baseline.defaults
        overrides=baseline.overrides
        stale=false
        scroll.contentY=0
    }
    function change(key,value) {
        invalid=""
        const next=Object.assign({},local ? overrides : defaults)
        if (key==="conventional") delete next.commitTypes
        if (value===undefined) delete next[key]
        else next[key]=value
        if (local) overrides=next
        else defaults=next
    }
    function toolNote(key) {
        if (section!=="Tools") return ""
        if (key==="mergeMode") return mergeMode==="Git" ?
            "Git mergetool may stage a successful resolution." : "Review the merged file before staging it."
        if (key==="gitProgram") {
            if (programs.gitProgram===undefined) return "Checking Git…"
            const current=programs.gitProgram || "Unavailable"
            return (programs.gitMissing ? "Missing override. Reset to use PATH.\n" : "")+
                "Running  "+current+(values.gitProgram && values.gitProgram!==current ? "\nAfter restart  "+values.gitProgram : "")
        }
        if (key==="editorMode" && editorModes().length===1) return "This editor handles its own windows."
        if (key==="mergetool" && mergeMode==="Git") return "git mergetool "+(values.mergetool ? "--tool="+values.mergetool : "· Git configuration")
        if (key==="mergeProgram" && mergeMode!=="Custom") return ""
        if (!["editor","difftool","mergeProgram","terminal"].includes(key)) return ""
        if (programs[key]===undefined) return "Checking…"
        const terminal=key==="terminal" ? terminalCommand() : null
        const executable=terminal ? terminal.program : programs[key]
        const args=({terminal:terminal?.arguments,difftool:values.diffArgs || "{left} {right}",
                     mergeProgram:values.mergeArgs || "{local} {base} {remote} {merged}"})[key] || ""
        return executable ? executable+"  "+args : (values[key] ? "Not found" : "No program selected")
    }
    function reset() {
        if (section==="Appearance" || section==="General") { profileRequest=-1; imported="" }
        if (section==="Appearance") {
            change("themeOverrides",undefined)
            for (const key of Object.keys(Materials.lightDefaults)) change(key,undefined)
        }
        if (section==="Toolbar") { change("pinned",undefined); change("hidden",undefined) }
        if (collections[section]) change(collections[section],undefined)
        if (section==="Tools") change("webBases",undefined)
        for (const field of fields) change(field.key,undefined)
    }
    function save() {
        if (profileRequest>=0 || stale || reviewing) return
        if (contrast) { invalid=contrast; return }
        if (mergeMode==="Custom" && !values.mergeProgram) {
            invalid="Select a custom merge program or use Git."; return
        }
        for (const data of [defaults,overrides]) {
            for (const key of Object.keys(Materials.lightDefaults)) {
                if (data[key]!==undefined && !Materials.validLight(data[key])) {
                    invalid="Use #RRGGBB for indicator lights in Appearance.";return
                }
            }
            if (data.mergeArgs && !["{local}","{remote}","{merged}"].every(token=>data.mergeArgs.includes(token))) {
                invalid="Include {local}, {remote} and {merged}. The common ancestor is {base}."; return
            }
            if (data.diffArgs && (!data.diffArgs.includes("{left}") || !data.diffArgs.includes("{right}"))) {
                invalid="Include both {left} and {right} in the diff arguments."; return
            }
            for (const base of Object.values(data.webBases || {}))
                if (!/^https:\/\/[^\s/?#@]+(?:\/[^?#\s]*)?$/.test(base)) {
                    invalid="Use an HTTPS web base without credentials, query or fragment.";return
                }
            for (const key of ["actions","templates","issues"]) {
                const list=data[key] || []
                if (new Set(list.map(row=>row.label.trim())).size!==list.length ||
                    list.some(row=>!row.label.trim() || !(row[key==="actions" ? "program" : key==="templates" ? "message" : "pattern"] || "").trim())) {
                    invalid="Complete each entry in "+key+" with a unique name.";return
                }
            }
            for (const action of data.actions || []) {
                const problem=Commands.inputProblem(action)
                if (problem) { invalid=action.label+" · "+problem; return }
            }
            for (const rule of data.issues || []) {
                if (/^https:\/\/(tracker\.example\/|[^/]+\/owner\/project\/)/.test(rule.url || "")) {
                    invalid="Set your issue tracker address before saving."; return
                }
                if (!work.validIssue(rule)) { invalid="Check the issue pattern and HTTPS address with {id}.";return }
            }
        }
        function normalized(values) {
            const result=Object.assign({},values)
            for (const [key,min,max] of [["uiSize",12,16],["tabWidth",1,16],["fontSize",10,25],["contextLines",1,100],["subjectGuide",0,250]]) {
                if (result[key]===undefined) continue
                if (String(result[key]).trim()==="") delete result[key]
                else result[key]=Math.max(min,Math.min(max,Math.round(Number(result[key]) || 0)))
            }
            return result
        }
        saving=work.saveSettings(project,baseline,normalized(defaults),normalized(overrides))
        stale=!saving
    }
    blockHelp: picking || menuVisible || referenceVisible
    component SettingKey: Hotkey { host: panel; scope: "Settings"; available: !panel.blockHelp }
    SettingKey { label: "Dismiss changes"; sequence: "Escape"; onActivated: panel.close() }
    SettingKey { label: "Close settings"; sequence: "Ctrl+W"; onActivated: panel.close() }
    SettingKey { label: "Save settings"; sequence: "Ctrl+S"; onActivated: panel.save() }
    SettingKey { command: "settings"; onActivated: panel.present() }
    property var browseTarget
    function browse(target) {
        browseTarget=target
        pickFile.open()
    }
    property string browseKey
    FileDialog {
        id: pickFile; objectName: "settingsFile"
        onAccepted: {
            const path=panel.work.localFile(selectedFile)
            if (panel.browseTarget) {
                if (typeof panel.browseTarget==="function") panel.browseTarget(path)
                else { panel.browseTarget.text=path; panel.browseTarget.textEdited() }
            } else panel.chooseTool(panel.browseKey,path)
            panel.browseTarget=null
        }
        onRejected: panel.browseTarget=null
    }
    FolderDialog {
        id: pickFolder; objectName: "settingsFolder"
        onAccepted: panel.change(panel.browseKey,panel.work.localFile(selectedFolder))
    }
    onSectionChanged: { refreshPrograms(); if (scroll) scroll.contentY=0; profileRequest=-1; imported=""; invalid="" }
    onActiveFocusItemChanged: {
        const item=activeFocusItem
        if (!item || !scroll || !item.activeFocus) return
        for (let p=item; p; p=p.parent) {
            if (p!==form) continue
            const top=item.mapToItem(form,0,0).y
            if (top<scroll.contentY) scroll.contentY=top
            else if (top+item.height>scroll.contentY+scroll.height) scroll.contentY=top+item.height-scroll.height
            break
        }
    }
    ColumnLayout {
        anchors.fill: parent; anchors.margins: panel.rim+5
        anchors.topMargin: panel.headerHeight; anchors.bottomMargin: panel.rim
        spacing: 10
        RowLayout {
            Layout.fillWidth: true; spacing: 5
            enabled: !panel.reviewing
            Key { id: general; objectName: "applicationSettings"; text: "Application"; lit: !panel.local; onClicked: panel.local=false }
            Key {
                objectName: "repositorySettings"
                visible: !!panel.project; text: "Repository"; lit: panel.local
                onClicked: panel.local=true
            }
            Label {
                Layout.fillWidth: true; Layout.leftMargin: 8
                text: panel.local ? panel.project : "Default settings"
                elide: Text.ElideMiddle; color: "#c0c7ce"
                Tip { shown: pathHover.hovered; text: parent.text }
                HoverHandler { id: pathHover }
            }
        }
        RowLayout {
            spacing: 9; Layout.fillWidth: true; Layout.fillHeight: true
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                enabled: !panel.reviewing
                Repeater {
                    model: panel.sections
                    delegate: Key {
                        required property string modelData
                        Layout.preferredHeight: Math.max(25,Math.min(34,(panel.height-218)/panel.sections.length))
                        objectName: "settings-"+modelData; Layout.preferredWidth: 116
                        text: modelData; lit: panel.section===modelData
                        onClicked: panel.section=modelData
                    }
                }
            }
            Rectangle {
            color: "#181d22"; border.color: "#0a0f12"; radius: 5
            Layout.fillWidth: true; Layout.fillHeight: true
            Flickable {
                id: scroll
                anchors.fill: parent; anchors.margins: 11; clip: true
                contentHeight: form.implicitHeight; boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: form
                    enabled: !panel.saving
                    width: scroll.width-settingsRail.trackWidth-4; spacing: 7
                    Label {
                        width: parent.width; height: 28
                        text: panel.section; color: "#ffc171"; font.pixelSize: 18; font.weight: Font.Black
                    }
                    Loader {
                        id: git
                        visible: active
                        width: parent.width
                        active: panel.visible && panel.section==="Git"
                        sourceComponent: GitSettings { panel: controller }
                    }
                    Loader {
                        id: collection
                        width: parent.width
                        visible: active
                        active: panel.visible && !!panel.collections[panel.section]
                        sourceComponent: CollectionSettings { panel: controller; collection: controller.collections[controller.section] || "" }
                    }
                    Repeater {
                        model: panel.fields
                        delegate: Column {
                            id: row
                            required property var modelData
                            required property int index
                            readonly property string key: modelData.key
                            readonly property bool toggle: modelData.toggle!==undefined
                            readonly property var value: key==="terminalPreset" ? panel.terminalPreset :
                                key==="mergeMode" ? panel.mergeMode : (panel.values[key] ?? modelData.toggle ?? modelData.fallback ?? "")
                            width: form.width; spacing: 7
                            visible: !["mergeArgs","mergeProgram","mergetool"].includes(key) ||
                                     (key==="mergetool") === (panel.mergeMode==="Git")
                            Label {
                                visible: !!text
                                text: ({theme:"Code",contextLines:"Patch",pullMethod:"Synchronization",difftool:"Comparison tools"})[row.key] || ""
                                font.weight: Font.Black; color: "#ffbf65"; height: 26
                            }
                            RowLayout {
                                width: parent.width; spacing: 5
                                Label { Layout.preferredWidth: Math.min(210,form.width*0.365); text: row.modelData.label; wrapMode: Text.Wrap }
                                Rocker {
                                    objectName: "setting-"+row.key
                                    visible: row.toggle; indicatorOnly: true
                                    text: row.modelData.label; checked: !!row.value
                                    onToggled: panel.change(row.key,checked)
                                }
                                Item { visible: row.toggle; Layout.fillWidth: true }
                                Field {
                                    visible: !row.toggle && !row.modelData.options; Layout.fillWidth: true; Layout.preferredHeight: 33
                                    objectName: "preference-"+row.key
                                    search: false
                                    readOnly: row.key==="terminalArgs" && !panel.values.terminal
                                    placeholderText: readOnly ? "Choose a terminal to edit arguments" : "Automatic"
                                    text: readOnly ? "" : String(row.value)
                                    onTextEdited: panel.chooseTool(row.key,text)
                                }
                                ChoiceKey {
                                    objectName: "choose-"+row.key
                                    value: row.key==="pullMethod" ? Commands.pullName(row.value) : String(row.value)
                                    placeholder: row.key==="pullMethod" ? "Last used per repository" : "Automatic"
                                    onChoosingChanged: panel.picking=choosing
                                    visible: !!row.modelData.choice || !!row.modelData.options || !!row.modelData.optionsList
                                    fullWidth: !!row.modelData.options; Layout.fillWidth: fullWidth
                                    options: row.key==="editorMode" ? panel.editorModes() : (row.modelData.options ? [] : [""]).concat(row.modelData.options || row.modelData.optionsList || panel.work.options[row.modelData.choice] || [])
                                    hint: "Choose "+row.modelData.label.toLowerCase()
                                    onChosen: value=>panel.chooseTool(row.key,value)
                                }
                                Key {
                                    objectName: "browse-"+row.key
                                    symbol: "more"; hint: "Browse…"; visible: !!row.modelData.file || !!row.modelData.folder
                                    onClicked: {
                                        panel.browseKey=row.key
                                        if (row.modelData.folder) pickFolder.open()
                                        else pickFile.open()
                                    }
                                }
                                Key {
                                    objectName: "resetGit"
                                    visible: row.key==="gitProgram" && !!row.value; text: "Reset"
                                    onClicked: panel.change(row.key,undefined)
                                }
                                Key {
                                    objectName: "inherit-"+row.key
                                    visible: panel.local && row.key!=="terminalPreset"
                                    enabled: panel.overrides[row.key]!==undefined
                                    text: enabled ? "Inherit" : "Default"
                                    onClicked: panel.change(row.key,undefined)
                                }
                            }
                            Label {
                                visible: !!text; width: parent.width; wrapMode: Text.WrapAnywhere
                                color: "#afc6d9"; font.pixelSize: 12; mono: true
                                text: panel.toolNote(row.key)
                            }
                        }
                    }
                    ColumnLayout {
                        width: parent.width
                        visible: panel.section==="Tools" && panel.local && panel.remoteNames.length>0
                        Label { text: "Web base for an SSH alias"; color: "#ffbf65"; font.bold: true }
                        ChoiceKey {
                            objectName: "webRemote"; options: panel.remoteNames; value: panel.webRemote
                            fullWidth: true; Layout.fillWidth: true
                            onChosen: name=>panel.webRemote=name
                            onChoosingChanged: panel.picking=choosing
                        }
                        Field {
                            objectName: "webBase"; Layout.fillWidth: true
                            search: false; placeholderText: "https://host.example/team"
                            text: panel.values.webBases?.[panel.webRemote] || ""
                            onTextEdited: panel.webChange(text)
                        }
                    }
                    ColumnLayout {
                        width: parent.width
                        visible: panel.section==="Appearance" || panel.section==="General"
                        id: profiles
                        readonly property bool theme: panel.section==="Appearance"
                        readonly property string importedKey: theme ? "themeOverrides" : "commitTypes"
                        RowLayout {
                            Key {
                                objectName: "importProfile"
                                text: profiles.theme ? "Import theme…" : "Import commit types…"
                                hint: "Load a SourceGit JSON file into the draft"
                                enabled: panel.profileRequest<0
                                onClicked: {
                                    const kind=profiles.theme ? "themeOverrides" : "conventional"
                                    panel.browse(path=>panel.importFile(kind,path))
                                }
                            }
                            Key {
                                visible: profiles.theme; objectName: "themeRepository"
                                text: "Theme collection"; symbol: "external"
                                hint: "Browse sourcegit-org/sourcegit-theme on GitHub"
                                onClicked: panel.work.visitThemes()
                            }
                            Key {
                                objectName: "resetImport"
                                visible: !!panel.values[profiles.importedKey]
                                text: "Reset import"
                                onClicked: {
                                    panel.profileRequest=-1
                                    panel.change(profiles.importedKey,undefined)
                                    if (!profiles.theme) panel.change("conventional",undefined)
                                    panel.imported=""
                                }
                            }
                        }
                        Label {
                            visible: !!panel.imported; text: panel.imported; color: "#97d8bf"
                            Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; maximumLineCount: 3; elide: Text.ElideRight
                        }
                        Rectangle {
                            visible: profiles.theme; objectName: "themePreview"
                            Layout.fillWidth: true; Layout.preferredHeight: 72
                            border.color: panel.preview.WindowBorder; radius: 3; clip: true; color: panel.preview.Window
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 3; spacing: 2
                                Rectangle {
                                    Layout.fillWidth: true; height: 20; color: panel.preview.Toolbar
                                    Label { anchors.centerIn: parent; text: "History"; color: panel.preview.FG1 }
                                }
                                Row {
                                    leftPadding: 7; spacing: 6
                                    Repeater {
                                        model: panel.preview.graph.slice(0,10)
                                        Rectangle { required property string modelData; color: modelData; width: 15; height: panel.preview.pen; y: 8 }
                                    }
                                    Label { text: "master"; color: panel.preview.SystemAccentColor }
                                    Label { text: "  Release"; color: panel.preview.FG1 }
                                }
                                RowLayout {
                                    spacing: 1
                                    Repeater {
                                        model: ["Diff.DeletedBG","Diff.AddedBG"]
                                        Rectangle {
                                            required property int index
                                            required property string modelData
                                            Layout.fillWidth: true; height: 20
                                            color: panel.preview[modelData] || (index ? "#18382e" : "#482728")
                                            Label { anchors.centerIn: parent; text: parent.index ? "+ after" : "− before"; color: panel.preview.FG1 }
                                        }
                                    }
                                }
                            }
                        }
                        Label { visible: profiles.theme && !!text; text: panel.contrast || panel.themeWarning; color: "#ffa995"; Layout.fillWidth: true; wrapMode: Text.Wrap }
                        Label {
                            visible: profiles.theme
                            Layout.fillWidth: true; wrapMode: Text.Wrap
                            text: "Import cabinet, text, diff and graph colors. Save to apply the draft."
                            color: "#acb9c0"; font.pixelSize: 12
                        }
                    }
                    Loader {
                        width: form.width; visible: active
                        active: panel.visible && panel.section==="Appearance"
                        sourceComponent: IndicatorSettings { panel: controller }
                    }
                    ToolbarEditor {
                        visible: panel.section==="Toolbar"
                        width: form.width
                        order: panel.values.pinned || ""; hidden: panel.values.hidden || ""
                        onUpdate: (name,value)=>panel.change(name,value)
                    }
                    Key {
                        visible: panel.section==="Toolbar" && panel.local && (panel.overrides.pinned!==undefined || panel.overrides.hidden!==undefined)
                        text: "Inherit toolbar"
                        onClicked: { panel.change("pinned",undefined); panel.change("hidden",undefined) }
                    }
                }
            }
            Rail { id: settingsRail; view: scroll }
            }
        }
        Label {
            visible: !!panel.invalid; text: panel.invalid
            Layout.fillWidth: true; color: "#ffba99"; wrapMode: Text.Wrap
        }
        RowLayout {
            visible: panel.stale
            Label { Layout.fillWidth: true; color: "#ffba99"; text: "Settings changed or could not be saved. Reload to review." }
            Key { objectName: "reloadSettings"; text: "Reload"; onClicked: panel.reload() }
        }
        RowLayout {
            Layout.fillWidth: true
            enabled: !panel.reviewing
            Key { visible: panel.section!=="Git"; text: "Reset section"; onClicked: panel.reset() }
            Item { Layout.fillWidth: true }
            Key { objectName: "cancelSettings"; text: "Cancel"; onClicked: panel.close() }
            Key { objectName: "saveSettings"; kind: Key.Primary; enabled: !panel.stale; text: panel.saving ? "Saving…" : "Save"; onClicked: panel.save() }
        }
    }
}
