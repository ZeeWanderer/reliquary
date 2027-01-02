pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

Item {
    id: panel
    required property Session session
    signal back()
    signal done()
    readonly property var host: session.host
    readonly property string title: session.profile.title
    property var entries: []
    property string selected: ""
    property var review: null
    readonly property string command: review?.action ?? ""
    property string issue: ""
    property bool all: false
    property bool listing: false
    property bool deferredList: false
    property string preferredId: ""
    property bool reviewing: false
    property bool reviewFailed: false
    readonly property var visibleEntries: all ? entries : entries.filter(entry => entry.own)
    readonly property var entry: visibleEntries.find(e => e.id === selected) ?? null
    readonly property var source: review?.source ?? null
    readonly property bool restoring: command === "Restore"
    readonly property bool renamed: restoring && !!source && source.name !== review.title
    readonly property string invalidReview: !review ? ""
        : reviewing ? "Checking this backup…"
        : reviewFailed ? "This backup changed or could not be read. Cancel and choose it again."
        : review.target !== session.current || review.title !== title
            ? "The edited profile changed. Cancel and review the current profile."
        : review.source && (review.source.id !== entry?.id || review.source.revision !== entry?.revision)
            ? "This backup changed or was removed. Cancel and choose a backup again."
        : ""
    readonly property bool writing: command === "Back up" || command === "Save as new"
    implicitHeight: command ? confirmation.y + confirmation.implicitHeight + 10 : 445

    function load(preferred = "") {
        issue = "";
        entries = [];
        preferredId = preferred;
        listing = true;
        // A queued create or delete must reach disk before we scan again.
        deferredList = host.saving;
        if (deferredList)
            return;
        const status = host.requestBackups(session.current, session.stored);
        if (status < 0)
            listingFailed();
        else if (status === 0)
            refresh(preferred);
    }
    function listingFailed() {
        listing = false;
        issue = "Some backups could not be read. Check the backup folder and reopen Backups.";
    }
    function refresh(preferred = "") {
        listing = false;
        // Capture the displayed time with the row. A refresh during review
        // must not change its label even if the other copy disappears.
        const times = new Map();
        const copies = host.backups(session.current, session.stored).map(copy => {
            const time = copy.valid ? Qt.formatDateTime(new Date(copy.created), "yyyy-MM-dd   hh:mm:ss") : "Unreadable";
            times.set(time, (times.get(time) ?? 0) + 1);
            return Object.assign({time}, copy);
        });
        for (const copy of copies) {
            if (!copy.valid || times.get(copy.time) > 1)
                copy.time += "   ·   #" + copy.id.slice(0, 8);
        }
        entries = copies;
        select(preferred);
    }
    function select(preferred = "") {
        selected = visibleEntries.some(e => e.id === preferred) ? preferred : visibleEntries[0]?.id ?? "";
        rail.interrupt();
        Qt.callLater(reveal);
    }
    function reveal() {
        const index = visibleEntries.findIndex(e => e.id === selected);
        if (index <= 0) rail.resetPosition();
        else rows.positionViewAtIndex(index, ListView.Contain);
    }
    function run(action) {
        issue = "";
        rail.interrupt();
        // A late listing can replace the selected row while review is open.
        review = action ? {action, target: session.current, title,
                           source: action === "Back up" ? null : entry,
                           expected: session.stored} : null;
        const status = host.reviewBackup(source?.id ?? "", source?.revision ?? "");
        reviewing = status > 0;
        reviewFailed = status < 0;
        if (writing) {
            field.text = action === "Back up" ? "" : review.source.name.slice(0, 71) + " restored";
            field.forceActiveFocus();
            field.selectAll();
        }
    }
    function submit() {
        if (!review || !apply.enabled)
            return;
        if (command === "Back up") {
            const id = host.backUp(session.current, field.text);
            if (id) {
                run("");
                all = false;
                load(id);
            } else issue = "Could not save this profile. Check its settings and storage.";
        } else if (command === "Restore") {
            if (session.restoreBackup(source, review.expected))
                done();
            else issue = "Profile or backup changed. Reopen the profile and try again.";
        } else if (command === "Save as new") {
            const index = host.copyBackup(review.target, source.id, source.revision, field.text);
            if (index >= 0) {
                session.choose(index);
                done();
            } else issue = index === -1 ? "Choose a unique profile name." : "Cannot copy this backup. Refresh and try again.";
        } else if (command === "Delete") {
            if (host.deleteBackup(source.id, source.revision)) {
                run("");
                load();
            } else issue = "Backup changed or could not be removed. Refresh and try again.";
        }
    }
    function stamp(data) {
        return data.time + (data.valid ? "   ·   " + count(data.count) : "");
    }
    function count(n) {
        return n === 1 ? "1 override" : n + " overrides";
    }
    Component.onCompleted: load()
    Component.onDestruction: { if (host) host.releaseBackups(); }
    Connections {
        target: panel.host
        function onBackupsReady() { panel.refresh(panel.listing ? panel.preferredId : panel.selected); }
        function onBackupListingFailed() { panel.listingFailed(); }
        function onBackupReviewed(valid) {
            panel.reviewing = false;
            panel.reviewFailed = !valid;
        }
        function onPersisted() {
            if (panel.deferredList)
                panel.load(panel.preferredId);
        }
    }

    Ink {
        text: panel.command === "Delete" ? "Delete backup" : panel.restoring ? "Restore to"
            : panel.command || (panel.host.demo ? "Profile backups   /   Sample" : "Profile backups")
        width: parent.width
        height: 21
        stamp: true
    }
    Ink {
        y: 22
        width: parent.width
        height: 29
        objectName: "backupProfile"
        text: panel.source && !panel.restoring ? panel.source.name || "Unreadable backup" : panel.review?.title ?? panel.title
        display: true
        font.pixelSize: 16
        Help { text: parent.text }
    }
    Item {
        visible: !panel.command
        anchors.fill: parent
        Row {
            y: 60
            spacing: 6
            Cap {
                objectName: "profileBackups"
                text: "This profile"
                width: 124
                height: 39
                latched: !panel.all
                enabled: !panel.listing
                onClicked: { panel.all = false; panel.select(); }
            }
            Cap {
                objectName: "allBackups"
                text: "All profiles"
                width: 124
                height: 39
                latched: panel.all
                enabled: !panel.listing
                onClicked: { panel.all = true; panel.select(); }
            }
            Cap {
                objectName: "newBackup"
                width: 130
                height: 39
                text: "Back up…"
                hint: enabled ? "Back up the edited profile’s own changes, including values hidden by shared locks."
                    : "Save the profile before making a backup."
                enabled: !panel.listing && panel.session.saved
                onClicked: panel.run("Back up")
            }
        }
        Well {
            y: 109
            width: parent.width
            height: 198
            base: "#18252b"
            ListView {
                id: rows
                objectName: "backupRows"
                activeFocusOnTab: count > 0
                keyNavigationEnabled: false
                Keys.onPressed: event => {
                    if (!count || event.modifiers !== Qt.NoModifier) return;
                    let i = panel.visibleEntries.findIndex(e => e.id === panel.selected);
                    if (event.key === Qt.Key_Home) i = 0;
                    else if (event.key === Qt.Key_End) i = count - 1;
                    else if (event.key === Qt.Key_Up) i = Math.max(0, i - 1);
                    else if (event.key === Qt.Key_Down) i = Math.min(count - 1, i + 1);
                    else return;
                    event.accepted = true;
                    rail.interrupt();
                    panel.selected = panel.visibleEntries[i].id;
                    panel.reveal();
                }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                anchors.fill: parent
                anchors.margins: 5
                model: panel.visibleEntries
                delegate: C.AbstractButton {
                    id: row
                    required property int index
                    required property var modelData
                    objectName: "backup_" + index
                    width: rows.width - rail.gutter
                    height: 47
                    hoverEnabled: true
                    Accessible.name: (modelData.name || "Unsupported or damaged backup") + " · " + panel.stamp(modelData) + " " + modelData.description
                        + (modelData.matches ? " · Matches current profile" : "")
                    Help { text: row.Accessible.name }
                    onClicked: {
                        rail.interrupt();
                        panel.selected = modelData.id;
                        rows.forceActiveFocus(Qt.MouseFocusReason);
                    }
                    background: Rectangle {
                        radius: 4
                        color: row.hovered ? "#53626b" : panel.selected === row.modelData.id ? "#44585a" : "#262e34"
                        border.color: panel.selected === row.modelData.id ? (rows.activeFocus ? "#8dfce0" : "#87afab") : "#414a51"
                        border.width: rows.activeFocus && panel.selected === row.modelData.id ? 2 : 1
                    }
                    contentItem: Column {
                        leftPadding: 12
                        topPadding: 4
                        spacing: 2
                        Row {
                            width: row.width - 24
                            Ink {
                                id: profile
                                readonly property real available: parent.width - match.width
                                width: row.modelData.description ? Math.floor(available * .46) : available
                                text: row.modelData.valid ? row.modelData.name : "Unsupported or damaged backup"
                            }
                            Ink {
                                id: note
                                objectName: "backupRowNote"
                                visible: !!row.modelData.description
                                width: profile.available - profile.width
                                leftPadding: 10
                                color: "#c8dfec"
                                text: row.modelData.description
                            }
                            Ink {
                                id: match
                                leftPadding: row.modelData.matches ? 8 : 0
                                text: row.modelData.matches ? "Matches profile" : ""
                                color: "#94eed8"
                                font.pixelSize: 13
                            }
                        }
                        Ink {
                            objectName: "backupRowStamp"
                            width: row.width - 24
                            text: panel.stamp(row.modelData)
                            font.pixelSize: 13
                            color: "#bfced3"
                        }
                    }
                }
            }
            ListScroll { id: rail; view: rows }
            Ink {
                visible: !rows.count
                anchors.centerIn: parent
                text: panel.deferredList && panel.host.saveFailed ? "Waiting for a successful save"
                    : panel.listing ? "Loading backups…" : panel.issue ? "Backups unavailable"
                    : panel.all ? "No backups yet" : "No backups for this profile"
            }
        }
        Ink {
            objectName: "backupDescription"
            y: 314
            width: parent.width
            height: 68
            wrapMode: Text.Wrap
            font.pixelSize: 14
            color: panel.issue ? "#ffa975" : "#cfdbdf"
            text: {
                if (!panel.entry)
                    return panel.issue || "Back up saved changes before trying a different setup.";
                const warning = panel.issue ? panel.issue + "\n" : "";
                if (!panel.entry.valid)
                    return warning + "This backup cannot be restored. Delete it only if you no longer need the file.";
                return warning + (panel.entry.description || (panel.entry.own ? "No description"
                    : "From another profile. Choose Save as new to make a separate copy."));
            }
            Help { text: parent.text }
        }
        Row {
            y: 393
            spacing: 6
            Cap { objectName: "backFromBackups"; text: "Back"; width: 70; onClicked: panel.back() }
            Cap {
                objectName: "deleteBackup"
                text: "Delete…"
                width: 81
                enabled: !!panel.entry
                hint: enabled ? "Review the selected backup before deleting it." : "Select a backup first."
                onClicked: panel.run("Delete")
            }
            Cap {
                objectName: "copyBackup"
                text: "Save as new…"
                width: 122
                enabled: !!panel.entry?.valid
                hint: !enabled ? "Select a readable backup first."
                    : panel.session.game ? "Create a variant in the edited game." : "Create a manual profile."
                onClicked: panel.run("Save as new")
            }
            Cap {
                objectName: "restoreBackup"
                width: 99
                text: "Restore…"
                enabled: !!panel.entry?.own && !panel.entry.matches && panel.session.saved
                hint: !panel.entry?.valid ? "Select a readable backup first."
                    : !panel.entry.own ? "Only the original profile can be restored in place."
                    : panel.entry.matches ? "This profile already matches the backup."
                    : panel.session.saved ? "Review before replacing this profile’s changes." : "Save the profile before restoring."
                onClicked: panel.run("Restore")
            }
        }
    }
    Column {
        id: confirmation
        visible: !!panel.command
        y: 58
        width: parent.width
        spacing: 12
        Ink {
            width: parent.width
            visible: panel.renamed
            text: "From " + (panel.source?.name ?? "")
            Help { text: parent.truncated ? parent.text : "" }
        }
        Ink {
            objectName: "backupStamp"
            width: parent.width
            color: "#cfdbdf"
            text: panel.command === "Back up" ? "Save " + panel.count(panel.session.fields.length) + " from this profile."
                : panel.source ? panel.stamp(panel.source) : ""
        }
        Ink {
            objectName: "backupNote"
            visible: !!panel.source?.valid
            width: parent.width
            maximumLineCount: 5
            wrapMode: Text.Wrap
            text: panel.source?.description || "No description"
            Help { text: parent.truncated ? parent.text : "" }
        }
        C.TextField {
            id: field
            objectName: "backupInput"
            visible: panel.writing
            width: parent.width
            height: 42
            maximumLength: panel.command === "Back up" ? 100 : 80
            placeholderText: panel.command === "Back up" ? "Description (optional)" : "New profile name"
            leftPadding: 12
            rightPadding: 12
            font.family: "Lato"
            font.pixelSize: 15
            color: "#b9f5ea"
            placeholderTextColor: "#90bcb4"
            selectionColor: "#336f66"
            selectedTextColor: "#ffffff"
            background: Well { radius: 5; base: "#112529" }
            onTextEdited: panel.issue = ""
            onAccepted: panel.submit()
        }
        Ink {
            objectName: "backupReview"
            width: parent.width
            height: 76
            wrapMode: Text.Wrap
            font.pixelSize: 14
            color: panel.issue || panel.invalidReview ? "#ffa975" : "#cfdbdf"
            text: panel.invalidReview || panel.issue || (panel.command === "Delete" ? "Permanently delete this backup? Your profiles and any other backups will stay in place."
                : panel.restoring ? "Replace this profile’s changes? Shared locks stay in place. Active settings can change immediately. Ctrl+Z undoes the restore."
                : panel.command === "Save as new" ? (panel.session.game ? "Create a variant of " + panel.review.title + ". Keep the current game choice." : "Create a separate profile for manual switching.")
                : panel.host.demo ? "This sample backup lasts until you close the editor."
                : "Includes saved settings behind locks. Inherited settings, panel locks, device permissions and game connections stay separate.")
            Help { text: parent.truncated ? parent.text : "" }
        }
        Row {
            spacing: 8
            Cap {
                objectName: "cancelBackup"
                text: "Cancel"
                width: 190
                onClicked: {
                    const id = panel.review?.source?.id ?? panel.selected;
                    panel.run("");
                    panel.load(id);
                    rows.forceActiveFocus(Qt.TabFocusReason);
                }
            }
            Cap {
                id: apply
                objectName: "applyBackup"
                text: panel.command
                width: 190
                enabled: !panel.host.saving && !panel.invalidReview && (panel.command !== "Save as new" || !!field.text.trim())
                showHint: !enabled && !panel.invalidReview
                hint: enabled ? text : panel.invalidReview || (panel.host.saving ? "Wait for the current save." : "Enter a name for the new profile.")
                ivory: enabled && !orange
                orange: enabled && panel.command === "Delete"
                onClicked: panel.submit()
            }
        }
    }
}
