pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: git
    required property var panel
    readonly property var work: panel.work
    readonly property string path: panel.project
    readonly property bool local: panel.local
    readonly property string scope: local ? "Local" : "Global"
    property var fields: []
    property string selected: "user.name"
    property int request: -1
    property bool saving: false
    property bool removing: false
    property bool review: false
    property string problem: ""
    property bool saved: false
    readonly property var entry: fields.find(f=>f.key===selected)
    readonly property var choices: ({
        "core.autocrlf":["true","false","input"],"core.eol":["lf","crlf","native"],
        "commit.cleanup":["strip","whitespace","verbatim","scissors","default"],
        "core.safecrlf":["true","false","warn"],"gpg.format":["openpgp","ssh","x509"],
        "pull.ff":["true","false","only"],"pull.rebase":["false","true","merges","interactive"],
        "diff.algorithm":["myers","minimal","patience","histogram"],
        "push.default":["simple","nothing","current","upstream","matching"],
        "merge.conflictstyle":["merge","diff3","zdiff3"]
    })[selected] || (/^(commit\.gpgsign|tag\.gpgsign|fetch\.prune(tags)?|user\.useconfigonly|rebase\.autostash|merge\.autostash|push\.autosetupremote|rerere\.enabled|submodule\.recurse|diff\.renames)$/.test(selected) ? ["true","false"] : [])
    spacing: 10
    function reload() {
        fields=[]
        saved=false
        review=false
        problem=""
        request=work.readGitSettings(path,local)
    }
    function choose(key) {
        selected=key
        proposed.text=entry?.explicit?.value ?? ""
        review=false
        saved=false
    }
    Component.onCompleted: reload()
    onLocalChanged: if (request>=0 || fields.length) reload()
    Connections {
        target: git.work
        function onGitSettingsReady(ticket,data,error) {
            if (ticket!==git.request) return
            git.request=-1
            git.problem=error
            git.fields=data.fields || []
            proposed.text=git.entry?.explicit?.value ?? ""
        }
        function onCompleted(action,success) {
            if (action!=="gitSetting" || !git.saving) return
            git.saving=false
            git.review=false
            if (!success) {git.problem=git.work.error;return}
            git.reload()
            git.saved=true
        }
    }
    Label { text: git.scope+" Git configuration"; color: "#ffbf65"; font.bold: true }
    Label {
        Layout.fillWidth: true; wrapMode: Text.Wrap
        text: git.local ? "Shared by this repository’s linked worktrees." : "Applies to all repositories unless overridden."
    }
    RowLayout {
        ChoiceKey {
            objectName: "gitKey"
            Layout.fillWidth: true; fullWidth: true
            hint: "Choose a Git setting"; options: git.fields.map(f=>f.key)
            value: git.selected; enabled: git.fields.length>0 && !git.saving && !git.review
            onChosen: key=>git.choose(key)
            onChoosingChanged: git.panel.picking=choosing
        }
        Key { objectName: "gitReload"; symbol: "refresh"; hint: "Reload Git settings"; enabled: !git.saving && !git.review; onClicked: git.reload() }
    }
    Key {
        visible: ["gpg.program","gpg.ssh.program","gpg.x509.program","commit.template"].includes(git.selected)
        objectName: "browseGitValue"; text: "Browse…"; enabled: proposed.enabled
        onClicked: git.panel.browse(proposed)
    }
    Label {
        objectName: "gitOrigin"
        Layout.fillWidth: true; wrapMode: Text.Wrap
        text: git.request>=0 ? "Reading configuration…" : git.entry?.origin ?
            "Effective   "+(git.entry.value || "(empty)")+"\n"+git.entry.scope+"   "+git.entry.origin : "No explicit value"
        color: "#a7c9e2"
    }
    RowLayout {
        Field {
            id: proposed
            objectName: "gitValue"; Layout.fillWidth: true; search: false
            enabled: !!git.entry && !git.saving && !git.review
            placeholderText: "Set "+git.scope.toLowerCase()+" value"
            onTextEdited: git.saved=false
            echoMode: git.selected==="http.proxy" && text.includes("@") ? TextInput.Password : TextInput.Normal
        }
        ChoiceKey {
            visible: git.choices.length>0; options: git.choices; value: proposed.text
            enabled: proposed.enabled; hint: "Choose value"
            onChoosingChanged: git.panel.picking=choosing
            onChosen: value=>{proposed.text=value;git.saved=false}
        }
    }
    RowLayout {
        visible: !git.review
        Key {
            objectName: "unsetGit"; text: "Remove override…"
            enabled: !!git.entry?.explicit && !git.work.writing && !git.problem
            onClicked: {git.removing=true;git.review=true}
        }
        Key {
            objectName: "reviewGit"; text: "Review change…"; kind: Key.Command
            enabled: !!git.entry && !git.problem && !git.work.writing && !!proposed.text.trim() && proposed.text!==git.entry?.explicit?.value
            onClicked: {git.removing=false;git.review=true}
        }
    }
    Label {
        visible: git.review
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#ffcd8b"
        text: git.scope+"  ·  "+git.selected+"\n"+(git.entry?.explicit?.value ?? "(unset)")+
              "   →   "+(git.removing ? "(unset)" : proposed.text)+"\nWrites Git configuration immediately."
    }
    RowLayout {
        visible: git.review; enabled: !git.work.writing
        Key { objectName: "cancelGit"; text: "Back"; onClicked: git.review=false }
        Key {
            objectName: "applyGit"; text: "Apply to Git"; kind: Key.Primary
            onClicked: {
                git.saving=true
                git.work.writeGitSetting(git.path,git.local,git.entry,proposed.text,git.removing)
            }
        }
    }
    Label {
        Layout.fillWidth: true; wrapMode: Text.Wrap
        visible: !!text; color: git.problem ? "#ffaf96" : "#80debb"
        objectName: "gitResult"
        text: git.problem || (git.saved ? "Saved to Git. Effective value refreshed." : "")
    }
}
