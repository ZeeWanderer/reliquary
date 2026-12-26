pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs as Native
import QtQuick.Layouts

PaperDialog {
    id: dialog
    objectName: "comparison"
    required property var ui
    readonly property var service: ui.account
    property var results: []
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
        const distance = keepPosition ? review.offset : 0
        const entries = service.entries
        results = entries.length ? ui.drawer.differences(entries) : []
        review.stop()
        Qt.callLater(function() { if (dialog.visible) review.seek(distance) })
    }
    function readUser() {
        if (username.text.trim() && !service.running) service.compareUser(username.text.trim())
    }
    onOpened: {
        update(false)
        if (!reviewing) username.forceActiveFocus()
    }
    onClosed: if (service.running) service.cancel()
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
        caps: true; color: "#776344"
    }
    component Mark: Column {
        required property string position
        required property string status
        Layout.preferredWidth: dialog.markWidth
        spacing: 5
        Ink {
            width: parent.width; mono: true; font.bold: true; font.pixelSize: 16
            color: "#245671"; text: parent.position
        }
        Ink { width: parent.width; font.pixelSize: 14; color: "#5c5942"; text: parent.status }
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
            ActionKey {
                dark: true; text: "Read lists"
                enabled: !!username.text.trim() && !dialog.service.running
                onClicked: dialog.readUser()
            }
            Ink { serif: true; font.italic: true; font.pixelSize: 17; text: "or"; color: "#816d4a" }
            ActionKey { text: "Compare export…"; enabled: !dialog.service.running; onClicked: file.open() }
        }
        Ink {
            Layout.fillWidth: true; Layout.rightMargin: dialog.endMargin
            wrapMode: Text.Wrap; color: "#695b40"; font.pixelSize: 14
            text: "For a JSON export, Tracker sends only media IDs to AniList to look up titles and lengths."
        }
        RowLayout {
            visible: !!dialog.service.status
            Layout.rightMargin: dialog.endMargin
            Ink {
                objectName: "comparisonStatus"; Layout.fillWidth: true; wrapMode: Text.Wrap
                text: dialog.service.status; font.bold: true
                color: dialog.service.failed ? "#a13f26" : "#305e52"
            }
            Ink {
                visible: !dialog.service.running && !dialog.service.failed
                mono: true; font.pixelSize: 14
                text: dialog.results.length ? dialog.results.length + " to review" : "Nothing to review"
                color: "#31594c"
            }
            ActionKey { visible: dialog.service.running; text: "Cancel"; onClicked: dialog.service.cancel() }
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
            Rectangle { Layout.fillWidth: true; Layout.rightMargin: dialog.endMargin; implicitHeight: 1; color: "#829792" }
            ScrollPane {
                id: review; objectName: "comparisonScroll"
                paperInset: 26; view: list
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
                                    color: "#6e6147"; font.pixelSize: 13
                                }
                                Row {
                                    spacing: 8
                                    Label {
                                        text: entry.offer.kind; color: dialog.ui.tint(entry.offer.kind)
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    ActionKey {
                                        text: "№ " + entry.offer.id + "  ↗"; size: 13; flatInk: true
                                        implicitHeight: 24; hint: "Open " + entry.offer.name + " on AniList"
                                        onClicked: dialog.ui.drawer.openLink(entry.offer.url)
                                    }
                                }
                            }
                            Mark {
                                position: (entry.offer.kind === "anime" ? "Ep " : "Ch ") + entry.offer.remote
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
                                    text: entry.offer.warning || ""; color: "#a03d28"; font.bold: true
                                    font.pixelSize: 14; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                                }
                                Column {
                                    anchors.centerIn: parent; visible: !entry.offer.warning; spacing: 3
                                    readonly property bool protectedCard: dialog.ui.protects(entry.offer.cardId)
                                    enabled: !protectedCard
                                    PaperCheck {
                                        id: adopt; text: "Use status"; font.pixelSize: 13
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        visible: !parent.protectedCard && !!entry.offer.statusChoice
                                    }
                                    ActionKey {
                                        text: parent.protectedCard ? "Draft open" : entry.offer.action || "Set status"; dark: true
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        implicitWidth: 132; enabled: !!entry.offer.action || adopt.checked
                                        onClicked: {
                                            if (!dialog.ui.acceptAction(this,entry.offer.id)) return
                                            const service = dialog.service
                                            if (dialog.ui.drawer.applyEntry(service.entries,entry.offer.id,adopt.checked))
                                                dialog.update(true)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.rightMargin: dialog.endMargin; implicitHeight: 1; color: "#88879991" }
        Ink {
            Layout.fillWidth: true; Layout.rightMargin: dialog.endMargin
            serif: true; font.italic: true; font.pixelSize: 17; color: "#345c65"; wrapMode: Text.Wrap
            text: "Each change saves one card in this cabinet. Your AniList account stays unchanged."
        }
    }
}
