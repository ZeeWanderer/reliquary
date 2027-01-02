pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: panel
    required property Session session
    readonly property string unit: session.selectedDevice.uid
    readonly property var allPanels: session.panelCatalog
    readonly property var rows: {
        const result = session.panels.map(p => ({ uid: unit, id: p.id, label: p.label, detail: "" }));
        for (const key of Object.keys(session.locks).sort()) {
            const [uid, id] = key.split("/");
            if (uid === unit && result.some(p => p.id === id))
                continue;
            const info = allPanels.find(p => p.id === id);
            result.push({ uid, id, label: info?.label ?? id, detail: session.unitName(uid) });
        }
        return result;
    }
    onUnitChanged: if (scroll) scroll.resetPosition()
    ListView {
        id: list
        objectName: "lockList"
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        spacing: 5
        model: panel.rows
        delegate: Rectangle {
            id: row
            required property var modelData
            readonly property string owner: panel.session.locks[modelData.uid + "/" + modelData.id] ?? ""
            readonly property bool locked: owner !== ""
            readonly property string device: modelData.detail || panel.session.selectedDevice.name
            width: list.width - scroll.gutter
            height: modelData.detail ? 84 : 68
            radius: 5
            color: locked ? "#323335" : "#202b31"
            Column {
                id: labels
                anchors.verticalCenter: parent.verticalCenter
                x: 12
                width: parent.width - 106
                spacing: 3
                Ink {
                    width: parent.width
                    text: row.modelData.detail
                    visible: !!text
                    stamp: true
                }
                Ink {
                    width: parent.width
                    text: row.modelData.label
                    font.pixelSize: 16
                }
                Ink {
                    width: parent.width
                    color: row.locked ? "#ffb883" : "#acedde"
                    text: row.locked ? row.owner : "Per profile"
                    font.pixelSize: 14
                }
            }
            Help {
                anchors.fill: labels
                text: row.device + " · " + row.modelData.label + "\n" + toggle.hint
            }
            NavigationKey {
                id: toggle
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                objectName: "lock_" + row.modelData.uid + "_" + row.modelData.id
                marks: panel.session.panelMarks(row.modelData.id, row.modelData.uid)
                customHint: (marks & 2) && row.locked && row.owner !== panel.session.profile.title && !panel.session.defaults
                    ? "this profile’s changes are hidden by " + row.owner : ""
                width: 78
                height: 36
                latched: row.locked
                enabled: row.locked || (!panel.session.defaults && panel.session.saved)
                text: latched ? "Unlock" : "Lock"
                hint: latched ? "Stop sharing " + row.owner + " and restore each profile’s own settings."
                    : panel.session.defaults ? "Select Desktop or a game to share its settings."
                    : "Use and edit " + panel.session.profile.title + " for every profile on this device."
                onClicked: panel.session.setLock(row.modelData.uid, row.modelData.id, !row.locked)
            }
        }
        Ink {
            visible: !list.count
            anchors.centerIn: parent
            text: "Select a device"
        }
    }
    ListScroll { id: scroll; view: list }
}
