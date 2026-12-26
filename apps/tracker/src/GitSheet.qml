pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Layouts
import QtQuick.Dialogs as Native

PaperDialog {
    id: sheet
    readonly property var printingFinish: parent?.Window.window?.printingFinish ?? Materials.builtin("classic").printing
    objectName: "gitSheet"
    required property var drawer
    readonly property var service: drawer.git
    readonly property var repo: service.details
    readonly property bool running: !!service.activity
    readonly property bool home: page === "home"
    readonly property bool addressNeeded: page === "clone" || page === "origin"
    readonly property bool folderNeeded: page === "clone" || page === "new" || page === "open"
    property string page: "home"
    property bool feedback: true
    property string suggestedTitle: ""
    width: 670
    locked: visible && running
    title: ({"home":"Catalogue & Git","new":"New catalogue","open":"Open catalogue",
             "clone":"Clone catalogue","origin":"Add a remote","push":"Push commits"})[page]
    emblem: Item {
        implicitWidth: 28; implicitHeight: 34
        Rectangle { x: 5; y: 6; width: 2; height: 22; color: sheet.printingFinish.positive }
        Rectangle { x: 6; y: 19; width: 19; height: 2; transformOrigin: Item.Left; rotation: -34; color: sheet.printingFinish.positive }
        Repeater {
            model: 3
            Rectangle {
                required property int index
                x: index===2 ? 18 : 2; y: [2,24,5][index]
                width: 8; height: 8; radius: 4
                color: index===2 ? "#d99846" : sheet.paperFinish.filter; border.color: sheet.printingFinish.positive; border.width: 2
            }
        }
    }

    function start() {
        page = "home"
        feedback = true
        suggestedTitle = ""
        titleLine.clear()
        open()
        service.inspect()
    }
    function choose(value) {
        page = value
        address.clear()
        folder.clear()
        feedback = false
        if (addressNeeded) address.forceActiveFocus()
        else if (folderNeeded) folder.forceActiveFocus()
    }
    function submit() {
        feedback = true
        if (page === "new") service.create(folder.text)
        else if (page === "open") service.open(folder.text)
        else if (page === "clone") service.clone(address.text,folder.text)
        else if (page === "origin") service.addOrigin(address.text)
        else if (page === "push") service.push()
    }
    Connections {
        target: sheet.service
        function onChanged() {
            if (!sheet.visible || sheet.running) return
            if (sheet.page === "push" && sheet.service.failed) sheet.page = "home"
            if (!titleLine.text || titleLine.text === sheet.suggestedTitle || !sheet.repo.count)
                titleLine.text = sheet.repo.title || ""
            sheet.suggestedTitle = sheet.repo.title || ""
        }
        function onCompleted() {
            if (!sheet.visible) return
            if (sheet.folderNeeded) sheet.close()
            sheet.page = "home"
            address.clear()
        }
    }
    Native.FolderDialog {
        id: picker
        title: sheet.page === "open" ? "Select the catalogue" : "Choose a parent folder"
        onAccepted: {
            const path = sheet.service.localPath(selectedFolder)
            if (path) folder.text = sheet.page === "open" ? path : path.replace(/\/$/,"") + "/.tracker"
        }
    }
    component Caption: Ink { caps: true; color: sheet.printingFinish.secondary; font.pixelSize: 12 }
    component Rule: Rectangle { Layout.fillWidth: true; height: 1; color: sheet.printingFinish.rule }
    component Body: Ink { Layout.fillWidth: true; wrapMode: Text.Wrap; elide: Text.ElideNone; color: sheet.printingFinish.secondary }
    component Line: PaperField { Layout.fillWidth: true; Layout.preferredHeight: 31; enabled: !sheet.running }

    contentItem: ColumnLayout {
        spacing: 14
        RowLayout {
            Layout.fillWidth: true; spacing: 12
            ColumnLayout {
                Layout.fillWidth: true; spacing: 4
                Caption { text: sheet.home ? "Catalogue folder" : "Current catalogue" }
                Ink {
                    id: location
                    Layout.fillWidth: true; mono: true; font.pixelSize: 14
                    text: sheet.drawer.path; elide: Text.ElideMiddle
                    HoverHandler { id: locationHover }
                    CardHint { offered: locationHover.hovered && location.truncated; text: sheet.drawer.path }
                }
            }
            RowLayout {
                visible: sheet.home; enabled: !sheet.running; spacing: 2
                PaperAction { text: "Open…"; treatment: PaperAction.Label; onClicked: sheet.choose("open") }
                PaperAction { text: "New…"; treatment: PaperAction.Label; onClicked: sheet.choose("new") }
                PaperAction { objectName: "gitClone"; text: "Clone…"; treatment: PaperAction.Label; enabled: !sheet.repo.missingGit; onClicked: sheet.choose("clone") }
            }
        }
        Rule {}
        Body {
            visible: sheet.home && !!sheet.repo.missingGit
            text: "Install Git to clone a catalogue, commit changes or push. Local editing is available."
        }
        ColumnLayout {
            visible: sheet.home && !!sheet.repo.canInit
            spacing: 14
            Body { text: "Start a local Git history for this catalogue. You choose when to commit and when to push." }
            PaperAction {
                Layout.alignment: Qt.AlignRight; text: "Initialize Git"; treatment: PaperAction.Primary
                enabled: !sheet.running
                onClicked: { sheet.feedback = true; sheet.service.initialize() }
            }
        }
        ColumnLayout {
            visible: sheet.home && !!sheet.repo.repository
            spacing: 13
            RowLayout {
                Caption { text: "Branch" }
                Ink { Layout.fillWidth: true; text: sheet.repo.branch || ""; mono: true; font.bold: true; color: sheet.printingFinish.positive }
                Ink { text: sheet.repo.head || "No commits yet"; mono: true; font.pixelSize: 13 }
                PaperAction {
                    text: "Recheck"; size: 13; treatment: PaperAction.Label; enabled: !sheet.running
                    hint: "Check local changes without contacting the remote"
                    onClicked: { sheet.feedback = true; sheet.service.inspect() }
                }
            }
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 54
                color: "#0c70502a"; border.color: "#70a58857"; radius: 2
                RowLayout {
                    anchors.fill: parent; spacing: 0
                    Repeater {
                        model: ["added","edited","removed"]
                        delegate: Item {
                            id: tally
                            required property string modelData
                            required property int index
                            Layout.fillHeight: true; Layout.fillWidth: true
                            Rectangle { visible: tally.index > 0; width: 1; height: parent.height; color: "#70a58857" }
                            Row {
                                anchors.centerIn: parent; spacing: 10
                                Ink {
                                    text: sheet.repo[tally.modelData] || 0; font.bold: true; font.pixelSize: 21; mono: true
                                    color: tally.index===2 && Number(text) ? sheet.printingFinish.alert : sheet.printingFinish.handwriting
                                }
                                Caption { anchors.verticalCenter: parent.verticalCenter; text: tally.modelData }
                            }
                        }
                    }
                }
            }
            Body {
                font.pixelSize: 13
                text: (sheet.repo.count ? (sheet.repo.setup ? "Includes " + sheet.repo.setup + (sheet.repo.setup === 1 ? " setup file" : " setup files") : sheet.repo.folders ? "Includes watch folders" : "Card files only") : "No catalogue changes")
                    + (sheet.repo.excluded ? "   ·   " + sheet.repo.excluded + (sheet.repo.excluded === 1 ? " other file excluded" : " other files excluded") : "")
            }
            RowLayout {
                visible: !!sheet.repo.count && !sheet.repo.problem
                Layout.fillWidth: true; spacing: 14
                Line {
                    id: titleLine; objectName: "gitTitle"; maximumLength: 180
                    placeholderText: "Commit title"; Accessible.name: placeholderText
                }
                PaperAction {
                    objectName: "gitCommit"; text: "Commit locally"; treatment: PaperAction.Primary
                    enabled: !sheet.running && !!titleLine.text.trim()
                    onClicked: { sheet.feedback = true; sheet.service.commit(titleLine.text) }
                }
            }
            Body { visible: !!text; text: sheet.repo.problem || ""; color: sheet.printingFinish.alert }
            Rule {}
            RowLayout {
                Layout.fillWidth: true; spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 4
                    Caption {
                        text: sheet.repo.remote ? sheet.repo.remote + " / " + sheet.repo.target : "Remote"
                        Layout.fillWidth: true
                    }
                    Ink {
                        Layout.fillWidth: true; elide: Text.ElideMiddle
                        text: sheet.repo.url || sheet.repo.remoteIssue || "No remote configured"
                    }
                    Ink {
                        visible: sheet.repo.ahead !== undefined
                        text: "Last known   " + (sheet.repo.ahead || 0) + " ahead   ·   " + (sheet.repo.behind || 0) + " behind"
                        font.pixelSize: 13; color: sheet.printingFinish.secondary
                    }
                }
                PaperAction {
                    visible: !!sheet.repo.canAddOrigin; enabled: !sheet.running
                    objectName: "gitOrigin"; text: "Add remote…"; onClicked: sheet.choose("origin")
                }
                PaperAction {
                    objectName: "gitPush"; visible: !!sheet.repo.url
                    enabled: !sheet.running && !!sheet.repo.head && !sheet.repo.problem
                    text: "Push…"; onClicked: sheet.choose("push")
                }
            }
        }
        ColumnLayout {
            visible: !sheet.home; spacing: 14
            Body {
                text: ({"clone":"Clone into a new folder. Tracker will check the cards before switching catalogues.",
                        "new":sheet.repo.missingGit ? "Create a new catalogue folder. You can initialize Git after installing it."
                            : "Create a new folder and a local Git repository. Your first commit is up to you.",
                        "open":"Select an existing folder containing tracker.json.",
                        "origin":"Connect this catalogue to an existing private repository as origin. Adding the address stays local.",
                        "push":"Push the committed history of " + sheet.repo.branch + " to " + sheet.repo.remote + "/" + sheet.repo.target
                            + ". This can include private notes and links. Uncommitted edits stay here."})[sheet.page] || ""
            }
            Body { visible: sheet.page === "push"; mono: true; text: sheet.repo.url || ""; color: sheet.printingFinish.handwriting }
            Caption { visible: sheet.addressNeeded; text: "Repository address" }
            Line {
                id: address; objectName: "gitAddress"; visible: sheet.addressNeeded
                placeholderText: "git@host:owner/tracker.git"; Accessible.name: "Repository address"
            }
            Caption { visible: sheet.folderNeeded; text: sheet.page === "open" ? "Catalogue folder" : "New folder" }
            RowLayout {
                visible: sheet.folderNeeded; spacing: 12
                Line { id: folder; objectName: "gitFolder"; placeholderText: "/path/to/.tracker"; Accessible.name: "Catalogue folder" }
                PaperAction { text: "Browse…"; treatment: PaperAction.Label; enabled: !sheet.running; onClicked: picker.open() }
            }
            Body {
                visible: sheet.folderNeeded; font.pixelSize: 13
                text: "Tracker will reopen this folder next time. MCP connections with an explicit path keep that path."
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight; spacing: 10
                PaperAction {
                    text: "Back"; treatment: PaperAction.Label; enabled: !sheet.running
                    onClicked: { sheet.choose("home"); if (!sheet.repo.repository) sheet.service.inspect() }
                }
                PaperAction {
                    objectName: "gitSubmit"; treatment: PaperAction.Primary
                    text: ({"new":"Create and open","clone":"Clone and open","open":"Open catalogue",
                            "origin":"Add origin","push":"Push branch"})[sheet.page] || ""
                    enabled: !sheet.running && (!sheet.addressNeeded || !!address.text.trim()) && (!sheet.folderNeeded || !!folder.text.trim())
                    onClicked: sheet.submit()
                }
            }
        }
        Body {
            objectName: "gitFeedback"; visible: !!text
            text: sheet.service.activity || (sheet.feedback ? sheet.service.message : "")
            color: sheet.service.failed ? sheet.printingFinish.alert : sheet.printingFinish.positive; font.bold: true
        }
    }
}
