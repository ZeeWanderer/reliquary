pragma ComponentBehavior: Bound
import QtQuick

FloatingPanel {
    id: picker
    required property Session session
    property string unit
    property int profileIndex
    property var snapshot: ({})
    property var members: []
    property var chosen: []
    property var targets: []
    property var lastNames: ({})
    property string problem
    readonly property bool replacing: members.length > 0 && !members.includes(unit)
    readonly property bool changed: chosen.length !== members.length - 1 || replacing || chosen.some(id => !members.includes(id))
    readonly property string sourceLock: session.lockOwner("pattern", unit)
    readonly property var source: device(unit)
    readonly property string sourceIssue: !visible ? ""
        : session.current !== profileIndex || session.profile.title !== snapshot.title ||
          session.selectedUid !== unit || sourceLock !== snapshot.lock || session.pattern !== snapshot.pattern
            ? "The keyboard, effect or profile changed. Reopen Sync."
        : !source?.lightingSyncReady ? "Wake or reconnect the source keyboard to continue."
        : !session.saved ? "Check the profile before applying changes." : ""
    readonly property string blocked: chosen.find(id => issue(id)) ?? ""
    width: 496
    height: column.implicitHeight + 32

    function device(id) {
        return session.roster.find(d => d.uid === id);
    }
    function label(id) {
        const name = device(id)?.name || lastNames[id] || session.host.savedDeviceName(id);
        if (!name) return "Keyboard · " + id.slice(0, 5);
        const duplicates = Object.keys(lastNames).filter(other => lastNames[other] === name);
        return duplicates.length > 1 ? name + " · " + id.slice(0, 5) : name;
    }
    function issue(id) {
        const lock = session.lockOwner("pattern", id);
        if (lock !== sourceLock)
            return lock ? "Lighting locked to " + lock : "Lock Lighting to " + sourceLock + " first";
        if (members.includes(id)) return "";
        const peer = device(id);
        if (!peer?.online) return "Reconnect this keyboard";
        return peer.lightingSyncReady ? "" : "Wake the keyboard to verify lighting support";
    }
    function updateTargets() {
        // Hold the order and the last name through a handoff. A disappearing
        // row must never delegate its next press to the following unit.
        const ids = new Set([...targets, ...members]);
        const names = Object.assign({}, lastNames);
        for (const d of session.roster) {
            if (d.lightingSyncReady) ids.add(d.uid);
            if (d.uid === unit || ids.has(d.uid)) names[d.uid] = d.name;
        }
        ids.delete(unit);
        lastNames = names;
        if (ids.size !== targets.length) {
            const before = rows.currentIndex;
            targets = Array.from(ids);
            rows.currentIndex = Math.max(0, before);
        }
    }
    function begin() {
        unit = session.selectedUid;
        profileIndex = session.current;
        snapshot = {title: session.profile.title, edits: session.stored, base: session.profile.base,
                    locks: session.locks, lock: sourceLock, pattern: session.pattern, effect: session.patternLabel};
        members = session.lightingMembers;
        chosen = members.includes(unit) ? members.filter(id => id !== unit) : [];
        problem = "";
        lastNames = {};
        targets = [];
        updateTargets();
    }
    onAboutToShow: begin()
    onOpened: {
        rows.forceLayout();
        bar.resetPosition();
        rows.forceActiveFocus(Qt.TabFocusReason);
    }
    Connections {
        target: picker.session
        enabled: picker.visible
        function onRosterChanged() { picker.updateTargets(); }
    }
    function togglePeer(id) {
        if (!id || sourceIssue || (!chosen.includes(id) && !members.includes(id) && issue(id))) return;
        problem = "";
        chosen = chosen.includes(id) ? chosen.filter(key => key !== id) : [...chosen, id];
    }
    function apply() {
        if (!applyButton.enabled) return;
        const group = chosen.length ? [unit, ...chosen] : [];
        const result = session.host.syncLighting(profileIndex, unit, group, snapshot);
        if (result.error) {
            problem = result.error;
            return;
        }
        if (!result.unchanged)
            session.rememberEdit(result, null, true);
        close();
    }
    contentItem: Column {
        id: column
        spacing: 10
        Ink {
            id: header
            stamp: true
            width: parent.width
            text: "Lighting sync   /   " + (picker.snapshot.title ?? "")
            Help { text: header.truncated ? header.text : "" }
        }
        Ink {
            id: origin
            display: true
            width: parent.width
            font.pixelSize: 19
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 14
            text: (picker.snapshot.effect ?? "") + " · " + (picker.source?.link || "Offline") + " · " + picker.label(picker.unit)
            Help { text: origin.truncated ? origin.text : "" }
        }
        Ink {
            width: parent.width
            wrapMode: Text.WordWrap
            text: "Share the background effect. Brightness, painted keys, typing and live access stay separate."
        }
        Well {
            width: parent.width
            height: Math.max(66, Math.min(4, rows.count) * 56 + 10)
            ListScroll { id: bar; view: rows }
            ListView {
                id: rows
                objectName: "syncTargets"
                readonly property string highlighted: picker.targets[currentIndex] ?? ""
                anchors.fill: parent
                anchors.margins: 5
                model: picker.targets
                clip: true
                interactive: false
                activeFocusOnTab: true
                keyNavigationEnabled: false
                boundsBehavior: Flickable.StopAtBounds
                Keys.onPressed: event => {
                    let next = currentIndex;
                    switch (event.key) {
                    case Qt.Key_Home: next = 0; break;
                    case Qt.Key_End: next = count - 1; break;
                    case Qt.Key_Up: next--; break;
                    case Qt.Key_Down: next++; break;
                    case Qt.Key_PageUp: next -= 4; break;
                    case Qt.Key_PageDown: next += 4; break;
                    case Qt.Key_Return:
                    case Qt.Key_Enter:
                    case Qt.Key_Space:
                        if (!event.isAutoRepeat) picker.togglePeer(picker.targets[currentIndex]);
                        break;
                    default: return;
                    }
                    event.accepted = true;
                    bar.interrupt();
                    currentIndex = Math.max(0, Math.min(count - 1, next));
                    positionViewAtIndex(currentIndex, ListView.Contain);
                }
                delegate: Rectangle {
                    id: row
                    required property int index
                    required property string modelData
                    readonly property var device: picker.device(modelData)
                    readonly property bool saved: picker.members.includes(modelData)
                    readonly property string issue: picker.issue(modelData)
                    readonly property bool pending: picker.replacing ? toggle.latched : toggle.latched !== saved
                    width: rows.width - bar.gutter
                    height: 56
                    color: "transparent"
                    radius: 5
                    border.color: rows.activeFocus && ListView.isCurrentItem ? "#8dfce0" : "transparent"
                    Ink {
                        id: title
                        x: 10
                        y: 6
                        width: parent.width - toggle.width - 32
                        text: picker.label(row.modelData)
                        Help { text: title.truncated ? title.text : "" }
                    }
                    Ink {
                        id: detail
                        x: 10
                        y: 29
                        width: title.width
                        font.pixelSize: 13
                        color: row.issue || row.pending ? "#ffbc7b" : "#b4c2c9"
                        text: row.issue || ((row.device?.online ? row.device.link : "Offline") +
                              (picker.sourceLock ? " · Locked" : "") +
                              (row.pending ? (toggle.latched ? " · Will link" : " · Will unlink")
                               : row.saved && picker.replacing ? " · In current group" : ""))
                        Help { text: detail.truncated ? detail.text : "" }
                    }
                    Cap {
                        id: toggle
                        objectName: "syncPeer_" + row.modelData
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        height: 38
                        width: 108
                        size: 14
                        focusPolicy: Qt.NoFocus
                        latched: picker.chosen.includes(row.modelData)
                        text: row.pending ? "Undo" : latched ? "Linked" : "Link"
                        Accessible.name: title.text + ". " + detail.text + ". " + hint
                        enabled: !picker.sourceIssue && (latched || row.saved || !row.issue)
                        hint: picker.sourceIssue || (row.pending ? "Undo this pending change."
                            : latched ? "Remove from this group. Keep the last shared effect."
                            : row.issue || "Use the background effect above when you apply.")
                        onClicked: {
                            rows.currentIndex = row.index;
                            rows.forceActiveFocus(Qt.MouseFocusReason);
                            picker.togglePeer(row.modelData);
                        }
                    }
                }
            }
        }
        Ink {
            id: status
            objectName: "syncStatus"
            width: parent.width
            height: 42
            wrapMode: Text.WordWrap
            color: picker.problem || picker.sourceIssue || picker.blocked || picker.replacing ? "#ffbc7b" : "#c6d0d4"
            text: picker.sourceIssue || picker.problem || (picker.blocked
                ? (picker.session.lockOwner("pattern", picker.blocked) !== picker.sourceLock
                   ? "Match the Lighting locks or remove " + picker.label(picker.blocked) + " from the selection."
                   : "Reconnect " + picker.label(picker.blocked) + " or undo its pending link.")
                : picker.replacing ? "Replace this profile’s group. Removed keyboards keep their last effect."
                : !picker.chosen.length && picker.members.length ? "Stop syncing and keep the last effect on each keyboard."
                : !picker.chosen.length ? "Choose a keyboard to link. Lighting locks must match."
                : "Changing the effect on one linked keyboard updates the group. Undo with Ctrl+Z.")
            Help { text: status.truncated ? status.text : "" }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            Cap {
                objectName: "cancelSync"
                width: 102
                height: 38
                text: "Cancel"
                hint: "Close without changing the group."
                onClicked: picker.close()
            }
            Cap {
                id: applyButton
                objectName: "applySync"
                width: 148
                height: 38
                ivory: enabled
                text: !picker.chosen.length && picker.members.includes(picker.unit) ? "Stop sync" : picker.replacing ? "Replace group" : "Apply"
                enabled: !picker.sourceIssue && !picker.blocked && picker.changed && (picker.chosen.length > 0 || picker.members.includes(picker.unit))
                showHint: enabled || (!picker.sourceIssue && !picker.blocked && !picker.problem)
                hint: !enabled ? (picker.members.length ? "The group has no pending changes." : "Choose another keyboard to link.")
                    : !picker.chosen.length ? "Unlink the keyboards. Each keeps its last effect."
                    : picker.replacing ? "Replace the group. Removed keyboards keep their last effect."
                    : "Save this lighting group in the edited profile. Live permissions stay unchanged."
                onClicked: picker.apply()
            }
        }
    }
}
