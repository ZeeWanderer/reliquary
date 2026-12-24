pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: editor
    required property var panel
    required property string collection
    readonly property var values: panel.values[collection] || []
    readonly property bool actions: collection==="actions"
    readonly property bool issues: collection==="issues"
    property string selectedId: ""
    property int current: 0
    readonly property int index: !issues ? Math.max(0,values.findIndex(v=>v.uid===selectedId)) : current
    function selectAction(uid) {
        if (uid) selectedId=uid
        else append()
    }
    function append() {
        const row=actions ? {uid:panel.work.newActionId(),label:"Untitled",scope:"Repository"} : issues ? {label:"Untitled"} : {uid:panel.work.newActionId(),label:"Untitled"}
        replace(values.concat([row]),values.length)
    }
    readonly property var selected: values[index] || ({})
    spacing: 9
    function replace(items,at) {
        panel.change(collection,items)
        current=Math.max(0,Math.min(at,items.length-1))
        if (!issues) selectedId=items[current]?.uid || ""
    }
    function edit(field,value) {
        const items=values.slice()
        items[index]=Object.assign({},selected,{[field]:value})
        replace(items,index)
    }
    function move(by) {
        const items=values.slice()
        items.splice(index+by,0,items.splice(index,1)[0])
        replace(items,index+by)
    }
    readonly property var presets: ({
        "GitHub issue": ["#([0-9]+)","github.com","/issues/"],
        "GitLab issue": ["#([0-9]+)","gitlab.com","/-/issues/"],
        "GitLab merge request": ["!([0-9]+)","gitlab.com","/-/merge_requests/"],
        "Gitee issue": ["#([0-9A-Z]{6,10})","gitee.com","/issues/"],
        "Gitee pull request": ["!([0-9]+)","gitee.com","/pulls/"],
        "Jira issue": ["([A-Z][A-Z0-9]+-[0-9]+)","","/browse/"],
        "Azure work item": ["AB#([0-9]+)","dev.azure.com","/_workitems/edit/"],
        "Gerrit change": ["Change-Id: *(I[0-9a-f]+)","","/q/"]
    })
    property var addresses: ({})
    property int ticket: -1
    function lookup() {
        addresses={}
        if (issues && panel.project && panel.project===panel.work.root)
            ticket=panel.work.loadDestinations(true,"*")
    }
    Connections {
        target: editor.panel.work
        function onDestinationsReady(items) {
            if (items.ticket===editor.ticket) editor.addresses=items.links || {}
        }
    }
    property string sharing: ""
    property int requested: -1
    property var storage: ({})
    property int picked: 0
    property bool saving: false
    readonly property var shared: storage.rules || []
    readonly property var source: shared[picked] || ({})
    readonly property var match: shared.find(entry=>entry.label===selected.label)
    function review(mode) {
        panel.invalid=""
        storage={}
        picked=0
        sharing=mode
        requested=panel.work.loadProfile("issues",panel.project)
    }
    function applyRule(remove) {
        const entry=sharing==="share" ? selected : source
        if (sharing==="read" && !remove) {
            const items=values.slice()
            const found=items.findIndex(row=>row.label===entry.label)
            const at=found<0 ? items.length : found
            items[at]=entry
            replace(items,at)
            sharing=""
            return
        }
        saving=panel.work.shareIssue(panel.project,storage.revision,entry,remove)
        if (!saving) panel.invalid="Check the active repository and issue rule."
    }
    Connections {
        target: editor.panel.work
        function onProfileReady(ticket,data) {
            if (ticket!==editor.requested || !editor.sharing) return
            editor.requested=-1
            if (data.error) { editor.sharing=""; editor.panel.invalid=data.error }
            else editor.storage=data
        }
        function onCompleted(action,ok) {
            if (action!=="shareIssue" || !editor.saving) return
            editor.saving=false
            editor.sharing=""
            if (!ok) editor.panel.invalid=editor.panel.work.error
        }
    }
    function addRule(label) {
        const [pattern,host,path]=presets[label]
        const candidates=Object.values(addresses).filter(url=>url.startsWith("https://"+host+"/"))
        const url=candidates.length===1 ? candidates[0] : host ? "https://"+host+"/{project}" : "https://{host}"
        replace(values.concat([{label,pattern,url:url+path+"{id}"}]),values.length)
    }
    Component.onCompleted: lookup()
    onCollectionChanged: { current=0; selectedId=""; if (panel) lookup() }
    ColumnLayout {
        visible: !!editor.sharing; Layout.fillWidth: true
        enabled: !editor.saving
        readonly property bool importing: editor.sharing==="read"
        id: confirmation
        Label {
            text: editor.requested>=0 ? "Reading .issuetracker…" : !confirmation.importing ? "Write to .issuetracker" :
                  editor.shared.length ? "Shared issue links" : "No entries in .issuetracker"
            font.bold: true; color: "#ffbf65"
        }
        ChoiceKey {
            visible: confirmation.importing && !!editor.shared.length
            options: editor.shared.map(row=>row.label)
            value: editor.source.label || ""; fullWidth: true; Layout.fillWidth: true
            hint: "Choose a shared rule"
            onChoosingChanged: editor.panel.picking=choosing
            onChosen: value=>editor.picked=options.indexOf(value)
        }
        Label {
            visible: editor.requested<0
            Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText
            readonly property var entry: confirmation.importing ? editor.source : editor.selected
            text: entry.label ? entry.label+"\n"+(entry.pattern || "")+"\n"+(entry.url || "") : ""
        }
        Label {
            visible: !confirmation.importing && !!editor.match
            Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText
            text: "Replaces\n"+(editor.match?.pattern || "")+"\n"+(editor.match?.url || "")
        }
        Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: confirmation.importing ? "Import copies this rule into the Settings draft, replacing any entry with the same name." :
                  "Write the working file now. Review and commit it separately to share the rule."
        }
        RowLayout {
            Key {
                objectName: "shareConfirm"; kind: Key.Primary
                text: confirmation.importing ? "Import to draft" : "Write file"
                enabled: editor.requested<0 && editor.panel.work.validIssue(confirmation.importing ? editor.source : editor.selected) &&
                         !editor.panel.work.writing
                onClicked: editor.applyRule(false)
            }
            Key {
                objectName: "unshareRule"; visible: confirmation.importing && !!editor.shared.length
                text: "Remove from file"; kind: Key.Danger
                enabled: !editor.panel.work.writing
                onClicked: editor.applyRule(true)
            }
            Key {
                objectName: "cancelShare"; text: "Cancel"
                onClicked: { editor.requested=-1; editor.sharing="" }
            }
        }
    }
    RowLayout {
        visible: editor.actions
        Label {
            Layout.fillWidth: true
            text: !editor.panel.local ? "Application actions" : editor.panel.overrides.actions===undefined ?
                  "Inherited from application · editing creates a repository list" : "Repository actions"
        }
        Key {
            objectName: "inheritActions"; text: "Use application list"
            visible: editor.panel.local && editor.panel.overrides.actions!==undefined
            onClicked: editor.panel.change("actions",undefined)
        }
    }
    RowLayout {
        visible: !editor.sharing
        ChoiceKey {
            objectName: "pick-"+editor.collection; Layout.fillWidth: true
            readonly property var labels: editor.values.map((v,i)=>(i+1)+"   "+(v.label || "Untitled"))
            options: labels; value: labels[editor.index] || ""; fullWidth: true
            enabled: labels.length>0; placeholder: "None"; hint: "Choose entry"
            onChoosingChanged: editor.panel.picking=choosing
            onChosen: value=>{
                editor.current=labels.indexOf(value)
                if (!editor.issues) editor.selectedId=editor.values[editor.current]?.uid || ""
            }
        }
        Key {
            objectName: "add-"+editor.collection; symbol: "plus"; hint: "Add entry"
            onClicked: editor.append()
        }
        Key { objectName: "up-"+editor.collection; symbol: "up"; hint: "Move up"; enabled: editor.index>0; onClicked: editor.move(-1) }
        Key { objectName: "down-"+editor.collection; symbol: "down"; hint: "Move down"; enabled: editor.index+1<editor.values.length; onClicked: editor.move(1) }
        Key {
            objectName: "remove-"+editor.collection; symbol: "close"; hint: "Remove from draft"; enabled: !!editor.values.length
            onClicked: editor.replace(editor.values.filter((_,i)=>i!==editor.index),editor.index)
        }
    }
    ChoiceKey {
        visible: editor.issues && !editor.sharing; objectName: "issuePreset"; fullWidth: true; Layout.fillWidth: true
        hint: "New issue rule"; placeholder: "Add from preset…"
        options: Object.keys(editor.presets); value: ""
        onChoosingChanged: editor.panel.picking=choosing
        onChosen: value=>editor.addRule(value)
    }
    ColumnLayout {
        visible: !editor.sharing && !!editor.values.length; Layout.fillWidth: true
        Label { text: "Name" }
        Field { objectName: "collectionName"; search: false; Layout.fillWidth: true; text: editor.selected.label || ""; onTextEdited: editor.edit("label",text) }
        Label { visible: editor.actions; text: "Program" }
        RowLayout {
            visible: editor.actions; Layout.fillWidth: true
            Field {
                id: program
                objectName: "actionProgram"; search: false; Layout.fillWidth: true
                text: editor.selected.program || ""; onTextEdited: editor.edit("program",text)
            }
            Key { objectName: "browseAction"; symbol: "more"; hint: "Find executable…"; onClicked: editor.panel.browse(path=>editor.edit("program",path)) }
        }
        Label { visible: editor.actions; text: "Show on" }
        ChoiceKey {
            objectName: "actionScope"; visible: editor.actions; fullWidth: true; Layout.fillWidth: true
            options: ["Repository","Commit","Branch","Tag","Remote","File"]; value: editor.selected.scope || "Repository"
            onChoosingChanged: editor.panel.picking=choosing
            onChosen: value=>editor.edit("scope",value)
        }
        Label { visible: editor.issues; text: "Issue pattern with one capture group" }
        Field {
            objectName: "issuePattern"; visible: editor.issues; search: false; Layout.fillWidth: true; placeholderText: "#([0-9]+)"
            text: editor.selected.pattern || ""; onTextEdited: editor.edit("pattern",text)
        }
        Label { text: editor.actions ? "Arguments, one per line" : editor.issues ? "HTTPS address with {id}" : "Commit message" }
        Editor {
            id: body
            objectName: "collectionBody"; Layout.fillWidth: true; Layout.preferredHeight: editor.issues ? 68 : 132
            readonly property string key: editor.actions ? "args" : editor.issues ? "url" : "message"
            text: editor.selected[key] || ""
            onTextChanged: if (body.editor.activeFocus && text!==(editor.selected[key] || "")) editor.edit(key,text)
        }
        Field {
            id: sample
            objectName: "issueSample"; visible: editor.issues; search: false
            Layout.fillWidth: true; placeholderText: "Try a commit message…"
            onTextEdited: editor.panel.invalid=""
        }
        Label {
            objectName: "issuePreview"
            visible: editor.issues && (!valid || !!sample.text)
            Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText
            readonly property bool valid: editor.issues && editor.panel.work.validIssue(editor.selected)
            readonly property string address: valid && sample.text ?
                editor.panel.work.matchIssues(sample.text,[editor.selected])[0]?.url || "" : ""
            text: !valid ? "Enter the project URL and a pattern with a capture group." : address || "No match"
            color: address ? "#99dabb" : "#ffc171"
        }
        Label {
            visible: editor.actions; Layout.fillWidth: true; wrapMode: Text.Wrap
            text: "{repo}  {id}  {file}  {branch}  {remote}  {tag}  {input}  {choice}  {checked}"
        }
        ActionInputs {
            visible: editor.actions; Layout.fillWidth: true
            definition: editor.selected
            onEdited: fields=>editor.edit("inputs",fields)
        }
        Field {
            visible: editor.actions && !!editor.selected.prompt; search: false; Layout.fillWidth: true; placeholderText: "Optional input prompt"
            text: editor.selected.prompt || ""; onTextEdited: editor.edit("prompt",text)
        }
        Field {
            visible: editor.actions && !!editor.selected.choices; search: false; Layout.fillWidth: true; placeholderText: "Choices separated by |"
            text: editor.selected.choices || ""; onTextEdited: editor.edit("choices",text)
        }
        RowLayout {
            visible: editor.actions
            Key {
                objectName: "legacyCheckbox"; visible: !!editor.selected.checkbox; text: "Ask for checkbox"; lit: !!editor.selected.checkbox
                onClicked: editor.edit("checkbox",!lit)
            }
            Key {
                objectName: "actionWait"; text: "Wait for completion"; lit: editor.selected.wait!==false
                onClicked: editor.edit("wait",!lit)
            }
        }
    }
    RowLayout {
        visible: !editor.sharing && editor.panel.local && editor.issues
        enabled: editor.panel.project===editor.panel.work.root && !editor.panel.work.bare
        Key {
            objectName: "shareRule"; text: "Share rule…"
            enabled: !!editor.selected.label && editor.panel.work.validIssue(editor.selected)
            onClicked: editor.review("share")
        }
        Key { objectName: "readShared"; text: "Shared rules…"; onClicked: editor.review("read") }
    }
    Key {
        visible: !editor.actions && editor.panel.local && !editor.sharing; enabled: editor.panel.overrides[editor.collection]!==undefined
        text: "Use application list"
        onClicked: {editor.panel.change(editor.collection,undefined);editor.current=0}
    }
}
