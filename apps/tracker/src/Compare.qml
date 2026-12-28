pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic
import QtQuick.Dialogs as Native
import QtQuick.Layouts

PaperDialog {
    id: dialog
    readonly property var printingFinish: parent?.Window.window?.printingFinish ?? Materials.builtin("classic").printing
    objectName: "comparison"
    required property var ui
    readonly property var service: ui.account
    property var results: []
    property real returnOffset: 0
    property bool comparing: false
    readonly property bool reviewing: results.length > 0
    readonly property int markWidth: 142
    readonly property int actionWidth: 150
    readonly property int preferredRowHeight: 85
    title: "Compare AniList"
    emblem: ProviderStamp { provider: "anilist" }
    tabSpace: review.overhang
    width: (reviewing ? 904 : 730) + tabSpace
    height: Math.min(implicitHeight,ui.height-58)

    function update(keepPosition) {
        returnOffset = keepPosition ? review.offset : 0
        comparing = true
        ui.drawer.compare(service)
    }
    function readUser() {
        if (username.text.trim() && !service.running) service.compareUser(username.text.trim())
    }
    onOpened: {
        update(false)
        if (!reviewing) username.forceActiveFocus()
    }
    onClosed: {
        if (service.running) service.cancel()
        ui.drawer.compare(null)
    }
    Connections {
        target: dialog.ui.drawer
        function onComparisonApplied() { if (dialog.visible) dialog.update(true) }
        function onComparisonReady(entries) {
            dialog.comparing = false
            dialog.results = entries
            review.stop()
            Qt.callLater(function() { if (dialog.visible) review.seek(dialog.returnOffset) })
        }
    }
    Connections {
        target: dialog.service
        function onChanged() { if (dialog.visible) dialog.update(false) }
    }
    Native.FileDialog {
        id: file
        title: "Choose an AniList JSON export"
        nameFilters: ["JSON files (*.json)"]
        onAccepted: dialog.service.compareFile(selectedFile)
    }
    component Label: Ink {
        caps: true; color: dialog.printingFinish.secondary
    }
    component Mark: Column {
        required property string position
        required property string status
        Layout.preferredWidth: dialog.markWidth
        spacing: 5
        Ink {
            width: parent.width; mono: true; font.bold: true; font.pixelSize: 16
            color: dialog.printingFinish.handwriting; text: parent.position
        }
        Ink { width: parent.width; font.pixelSize: 14; color: dialog.printingFinish.secondary; text: parent.status }
    }

    contentItem: ColumnLayout {
        spacing: 14
        RowLayout {
            Layout.rightMargin: dialog.endMargin
            spacing: 14
            PaperField {
                id: username; objectName: "aniUsername"; Layout.fillWidth: true
                placeholderText: "Public AniList username"; Accessible.name: placeholderText
                enabled: !dialog.service.running; onAccepted: dialog.readUser()
            }
            PaperAction {
                treatment: PaperAction.Primary; text: "Read lists"
                enabled: !!username.text.trim() && !dialog.service.running
                onClicked: dialog.readUser()
            }
            Ink { serif: true; font.italic: true; font.pixelSize: 17; text: "or"; color: dialog.printingFinish.annotation }
            PaperAction { text: "Compare export…"; enabled: !dialog.service.running; onClicked: file.open() }
        }
        Ink {
            Layout.fillWidth: true; Layout.rightMargin: dialog.endMargin
            wrapMode: Text.Wrap; color: dialog.printingFinish.secondary; font.pixelSize: 14
            text: "For a JSON export, Tracker sends only media IDs to AniList to look up titles and lengths."
        }
        RowLayout {
            visible: !!dialog.service.status
            Layout.rightMargin: dialog.endMargin
            Ink {
                objectName: "comparisonStatus"; Layout.fillWidth: true; wrapMode: Text.Wrap
                text: dialog.service.status; font.bold: true
                color: dialog.service.failed ? dialog.printingFinish.alert : dialog.printingFinish.positive
            }
            Ink {
                visible: !dialog.service.running && !dialog.service.failed
                mono: true; font.pixelSize: 14
                text: dialog.comparing ? "Comparing…" : dialog.results.length ? dialog.results.length + " to review" : "Nothing to review"
                color: dialog.printingFinish.positive
            }
            PaperAction { visible: dialog.service.running; text: "Cancel"; onClicked: dialog.service.cancel() }
        }
        ColumnLayout {
            visible: dialog.reviewing
            Layout.fillWidth: true; Layout.fillHeight: true
            spacing: 0
            RowLayout {
                Layout.fillWidth: true; Layout.rightMargin: dialog.endMargin
                spacing: 12; Layout.preferredHeight: 30
                Label { Layout.fillWidth: true; text: "Title" }
                Label { Layout.preferredWidth: dialog.markWidth; text: "AniList" }
                Label { Layout.preferredWidth: dialog.markWidth; text: "This cabinet" }
                Label { Layout.preferredWidth: dialog.actionWidth; text: "Action"; horizontalAlignment: Text.AlignHCenter }
            }
            ScrollPane {
                id: review; objectName: "comparisonScroll"
                frame: ScrollPane.Ledger; paperInset: 26; view: list
                Layout.fillHeight: true; Layout.fillWidth: true
                Layout.preferredHeight: Math.min(5,dialog.results.length)*dialog.preferredRowHeight
                ListView {
                    id: list; objectName: "comparisonList"
                    anchors.fill: parent; pixelAligned: false; clip: true; model: dialog.results
                    boundsBehavior: Flickable.StopAtBounds
                    // Show whole entries at rest, with room for both a checkbox and an action.
                    readonly property real rowHeight: height > 0 ? height/Math.max(1,Math.floor(height/76)) : dialog.preferredRowHeight
                    delegate: Item {
                        id: entry
                        required property var modelData
                        readonly property var offer: modelData
                        readonly property bool hasLocal: !!offer.cardId
                        readonly property bool differentTitle: hasLocal && offer.name !== offer.localName
                        width: list.width; height: list.rowHeight
                        Rectangle { width: parent.width; height: 1; anchors.bottom: parent.bottom; color: "#7994a2a3" }
                        RowLayout {
                            anchors.fill: parent; spacing: 12
                            Column {
                                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 2
                                Ink {
                                    width: parent.width; text: entry.offer.name
                                    font.bold: true; font.pixelSize: 19; serif: true
                                }
                                Ink {
                                    visible: entry.differentTitle; width: parent.width
                                    text: "Filed as “" + (entry.offer.localName || "") + "”"
                                    color: dialog.printingFinish.secondary; font.pixelSize: 13
                                }
                                Row {
                                    spacing: 8
                                    Label {
                                        text: entry.offer.kind; color: dialog.ui.tint(entry.offer.kind)
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    PaperAction {
                                        text: "№ " + entry.offer.id + "  ↗"; size: 13; treatment: PaperAction.Label
                                        implicitHeight: 24; hint: "Open " + entry.offer.name + " on AniList"
                                        onClicked: dialog.ui.drawer.openLink(entry.offer.url)
                                    }
                                }
                            }
                            Mark {
                                position: entry.offer.remotePosition || (entry.offer.kind === "anime" ? "Ep " : "Ch ") + entry.offer.remote
                                status: dialog.ui.stateName(entry.offer.state)
                            }
                            Mark {
                                position: entry.offer.localProgress || "—"
                                status: entry.hasLocal ? (entry.offer.part ? "Part " + entry.offer.part + " · " : "") +
                                        dialog.ui.stateName(entry.offer.localState) :
                                        entry.offer.action === "Add card" ? "New title" : ""
                            }
                            Item {
                                Layout.preferredWidth: dialog.actionWidth; Layout.fillHeight: true
                                Ink {
                                    visible: !!entry.offer.warning
                                    width: parent.width; anchors.verticalCenter: parent.verticalCenter
                                    text: entry.offer.warning || ""; color: dialog.printingFinish.alert; font.bold: true
                                    font.pixelSize: 14; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                                }
                                Column {
                                    anchors.centerIn: parent; visible: !entry.offer.warning; spacing: 3
                                    readonly property bool protectedCard: dialog.ui.protects(entry.offer.cardId)
                                    enabled: !protectedCard && !dialog.ui.drawer.busy && !dialog.comparing
                                    PaperCheck {
                                        id: adopt; text: "Use status"; font.pixelSize: 13
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        visible: !parent.protectedCard && !!entry.offer.statusChoice
                                    }
                                    PaperAction {
                                        text: parent.protectedCard ? "Draft open" : entry.offer.action || "Set status"; treatment: PaperAction.Primary
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        implicitWidth: 132; enabled: !!entry.offer.action || adopt.checked
                                        onClicked: {
                                            if (!dialog.ui.acceptAction(this,entry.offer.id)) return
                                            const service = dialog.service
                                            dialog.ui.drawer.applyEntry(service,entry.offer.id,adopt.checked)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Ink {
            Layout.fillWidth: true; Layout.rightMargin: dialog.endMargin
            serif: true; font.italic: true; font.pixelSize: 17; color: dialog.printingFinish.heading; wrapMode: Text.Wrap
            text: "Each change saves one card in this cabinet. Your AniList account stays unchanged."
        }
    }
}
