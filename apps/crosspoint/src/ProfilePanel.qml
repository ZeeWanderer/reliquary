pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C
import Reliquary.Desktop

Well {
    id: panel
    required property Session session
    signal scripts()
    property int section: 0
    readonly property bool horizontal: width >= 870
    readonly property int controls: horizontal ? Math.min(400, Math.round(width * .38)) : width
    function focusSection() {
        tabs.itemAt(section)?.forceActiveFocus(Qt.TabFocusReason);
    }
    readonly property bool changes: section === 1
    readonly property string uid: session.selectedDevice.uid
    // The ordinary Changes list stays flat. Build the directory only
    // when requested. Names and list positions can change on reconnect.
    property bool byFeature: false
    property string selection: ""
    readonly property bool directory: changes && byFeature && !selection
    // The changes list owns raw fields, including any hidden by locks.
    // Indicate activity only where there is a confirmed matching setting.
    readonly property int changeMarks: !session.customized ? 0
        : session.fields.some(key => {
            const cut = key.indexOf("/");
            return cut > 0 && (session.settingMarks(key.slice(cut + 1), key.slice(0, cut)) & 1);
        }) ? 3 : 2
    readonly property var groups: {
        if (!changes || !byFeature)
            return [];
        const catalog = session.panelCatalog;
        const result = new Map();
        for (const key of session.fields) {
            const slash = key.indexOf("/");
            const device = key.slice(0, slash);
            const feature = session.host.panelFor(key.slice(slash + 1));
            const id = device + "/" + feature;
            if (!result.has(id)) {
                const label = catalog.find(p => p.id === feature)?.label ?? "Other settings";
                result.set(id, { id, device, feature, label, keys: [] });
            }
            result.get(id).keys.push(key);
        }
        return Array.from(result.values());
    }
    readonly property var group: selection ? groups.find(g => g.id === selection) : null
    readonly property var rows: !changes ? session.deviceFields.map(name => uid + "/" + name)
        : directory ? [] : selection ? (group?.keys ?? []) : session.fields
    readonly property string owner: !group || session.defaults ? "" : session.locks[selection] ?? ""
    readonly property string impact: !group ? "" : !group.feature ? "Review individual changes." :
        (group.keys.includes(group.device + "/syncLighting") ? "Unlinks lighting. " : "") +
        (owner === session.profile.title ? "Shared across profiles." : owner ? "Hidden by " + owner + ". Lock stays." :
         session.defaults ? "Resets shared defaults." : "Returns to Defaults.")
    function resetView() {
        selection = "";
        byFeature = false;
        if (scroll) scroll.resetPosition();
    }
    onSectionChanged: resetView()
    onUidChanged: resetView()
    onSelectionChanged: if (scroll) scroll.resetPosition()
    Connections {
        target: panel.session
        function onCurrentChanged() { panel.resetView() }
    }
    radius: 9
    base: "#141d22"
    objectName: "profileInspector"
    Ink {
        id: heading
        objectName: "featureHeading"
        x: 16
        y: 15
        width: panel.controls - 34 - (scriptsKey.visible ? 94 : 0)
        text: panel.group ? panel.session.unitName(panel.group.device, true)
            : panel.session.defaults ? "Shared defaults" : "Editing profile"
        stamp: true
        Help { text: heading.truncated ? heading.text : "" }
    }
    Ink {
        x: 16
        y: 36
        width: panel.controls - 34 - (scriptsKey.visible ? 94 : 0)
        text: panel.session.profile.title
        Help { text: parent.truncated ? parent.text : "" }
        font.pixelSize: 18
        display: true
    }
    Cap {
        id: scriptsKey
        objectName: "profileScripts"
        text: "Scripts…"
        visible: !panel.session.defaults
        enabled: !panel.session.host.loading && !panel.session.host.saving
        width: 92
        height: 36
        y: 18
        x: panel.controls - width - 12
        hint: "Edit and test Lua scripts or review live access for this profile."
        onClicked: panel.scripts()
    }
    Row {
        y: 75
        x: 12
        spacing: 5
        Repeater {
            id: tabs
            model: ["This device", "Changes  " + panel.session.fields.length, "Locks" + (panel.session.locked.length ? "  " + panel.session.locked.length : "")]
            NavigationKey {
                required property int index
                required property string modelData
                objectName: ["showDevice", "showChanges", "showLocks"][index]
                marks: index === 0 ? panel.session.marks("panels") : index === 1 ? panel.changeMarks : panel.session.lockMarks
                activityHint: marks & 1 ? "active on the device with " + panel.session.host.active : ""
                width: Math.floor((panel.controls - 34) * [0.36, 0.37, 0.27][index])
                height: 37
                latched: panel.section === index
                text: modelData
                size: 13
                hint: ["See this device’s values and where they come from.", "Review this profile’s own saved settings, including hidden overrides.", "Use one profile’s settings across every game."][index]
                onClicked: panel.section = index
            }
        }
    }
    ListView {
        id: list
        visible: panel.section !== 2 && !panel.directory
        objectName: "profileValues"
        x: panel.horizontal ? panel.controls + 6 : 11
        y: panel.horizontal ? 12 : 126
        width: parent.width - x - 11
        height: parent.height - y - (panel.horizontal ? 12 : 86)
        model: panel.rows
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        spacing: 3
        delegate: Item {
            id: line
            required property string modelData
            readonly property string device: modelData.split("/")[0]
            readonly property string name: modelData.slice(device.length + 1)
            readonly property var session: panel.session
            readonly property var fields: panel.changes ? session.stored : session.overrides
            readonly property bool own: modelData in fields
            readonly property int marks: session.settingMarks(name, device)
            readonly property bool localEdit: (marks & 2) !== 0
            readonly property var base: session.inherited(name, device)
            readonly property var value: fields[modelData] ?? base
            readonly property string owner: session.lockOwner(name, device)
            readonly property bool hiddenEdit: localEdit && owner !== "" && owner !== session.profile.title
            readonly property string source: hiddenEdit && panel.changes ? "Hidden by " + owner :
                owner ? "Locked · " + owner + (hiddenEdit ? " · local edit hidden" : "") : session.source(name, device)
            readonly property string unitName: session.unitName(device)
            width: list.width - scroll.gutter
            height: 68
            Rectangle {
                anchors.fill: parent
                radius: 5
                color: line.localEdit ? "#323335" : "#202b31"
                Rectangle {
                    visible: line.localEdit
                    x: 3
                    y: 7
                    width: 2
                    height: parent.height - 14
                    color: "#ffae73"
                }
            }
            Column {
                id: description
                x: 12
                y: 7
                width: parent.width - 103
                spacing: 2
                Ink {
                    width: parent.width
                    text: line.session.title(line.name)
                    font.pixelSize: 15
                }
                Ink {
                    width: parent.width
                    text: line.value === undefined ? "Unavailable" : line.session.format(line.name, line.value)
                    color: "#acedde"
                    font.pixelSize: 13
                }
                Ink {
                    width: parent.width
                    text: (panel.changes && !panel.selection ? line.unitName + " · " : "") + line.source
                    color: line.localEdit ? "#ffb883" : "#b9c8ce"
                    font.pixelSize: 12
                }
            }
            Help {
                anchors.fill: description
                text: line.session.title(line.name) + " · " + line.unitName + "\n" + line.source + (line.name === "dpi" && line.value ? "\nStages: " + line.value.levels.join(", ") : "") + (line.base === undefined ? "" : "\n" + (line.session.defaults ? "Built-in" : "Inherited") + ": " + line.session.format(line.name, line.base)) + "\n" + status.description
            }
            StateLamps {
                id: status
                objectName: "fieldState_" + line.modelData
                marks: line.marks
                activityHint: marks & 1 ? "active setting on the device with " + line.session.host.active : ""
                customHint: line.hiddenEdit ? "this profile’s edit is hidden by " + line.owner : ""
                anchors.right: parent.right
                anchors.rightMargin: 10
                y: 5
            }
            Cap {
                anchors.right: parent.right
                anchors.rightMargin: 7
                anchors.verticalCenter: parent.verticalCenter
                objectName: (line.own ? "clear_" : "keep_") + line.name
                width: 76
                height: 34
                size: 13
                text: panel.changes && line.hiddenEdit ? "Clear" : line.name === "syncLighting" ? "Unlink" : line.own ? (line.session.defaults ? "Reset" : "Inherit") : "Keep"
                visible: line.own || (!line.session.defaults && !panel.changes)
                Accessible.description: status.description
                hint: panel.changes && line.hiddenEdit ? "Remove this profile’s hidden override. The lock will stay in place." : line.own ? line.session.sourceHint(line.name, line.device) : "Keep this value" + (line.owner ? " in " + line.owner : "") + " even if Defaults changes later."
                onClicked: panel.changes ? line.session.clearStored([line.modelData]) : line.own ? line.session.clearField(line.modelData) : line.session.keep(line.name)
            }
        }
        Ink {
            visible: !list.count
            anchors.centerIn: parent
            text: panel.selection ? "No changes for this feature" : panel.changes ? "No overrides in this profile"
                : panel.uid ? "No settings available" : "Select a device"
            color: "#bccbd1"
        }
    }
    ListScroll { id: scroll; view: list }
    Loader {
        anchors.fill: list
        active: panel.section === 2
        sourceComponent: PanelLocks { session: panel.session }
    }
    Loader {
        anchors.fill: list
        active: panel.directory
        sourceComponent: Item {
            ListView {
                id: directoryList
                objectName: "featureList"
                anchors.fill: parent
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                spacing: 4
                model: panel.groups
                delegate: NavigationKey {
                    id: item
                    required property var modelData
                    readonly property string unit: panel.session.unitName(modelData.device, true)
                    objectName: "feature_" + modelData.id
                    marks: modelData.keys.some(key => panel.session.settingMarks(key.slice(modelData.device.length + 1), modelData.device) & 1) ? 3 : 2
                    activityHint: marks & 1 ? "a setting is active on the device with " + panel.session.host.active : ""
                    width: directoryList.width - directoryScroll.gutter
                    height: 55
                    Accessible.name: modelData.label + " · " + unit + " · " + modelData.keys.length + (modelData.keys.length === 1 ? " change" : " changes")
                    hint: "Review " + modelData.label + " on " + unit + "."
                    onClicked: panel.selection = modelData.id
                    contentItem: Item {
                        Column {
                            x: 10
                            width: parent.width - 76
                            anchors.verticalCenter: parent.verticalCenter
                            Ink { width: parent.width; text: item.modelData.label }
                            Ink { width: parent.width; text: item.unit; color: "#bce6db"; font.pixelSize: 13 }
                        }
                        Ink {
                            anchors.right: parent.right
                            anchors.rightMargin: 9
                            anchors.verticalCenter: parent.verticalCenter
                            text: item.modelData.keys.length + "  ›"
                        }
                    }
                }
                Ink {
                    visible: !directoryList.count
                    anchors.centerIn: parent
                    text: "No overrides in this profile"
                }
            }
            ListScroll { id: directoryScroll; view: directoryList }
        }
    }
    Item {
        visible: panel.changes
        x: 12
        y: panel.horizontal ? 124 : parent.height - 80
        height: 72
        width: panel.controls - 24
        Ink {
            id: impact
            objectName: "featureImpact"
            width: parent.width
            height: 34
            font.pixelSize: 13
            wrapMode: Text.WordWrap
            color: panel.group ? "#ffbe8f" : "#b8c6cc"
            text: panel.group ? panel.group.label + " · " + panel.impact
                : panel.selection ? "No saved changes for this feature."
                : panel.directory ? "Select a device feature to review its changes."
                : "Saved here, including changes hidden by locks."
            Help { text: impact.truncated ? impact.text : "" }
        }
        Row {
            y: 38
            width: parent.width
            spacing: 5
            NavigationKey {
                objectName: "featureDirectory"
                marks: panel.changeMarks
                activityHint: marks & 1 ? "a setting is active on the device with " + panel.session.host.active : ""
                width: parent.width - 79 - (revert.visible ? revert.width + 5 : 0)
                height: 34
                size: 13
                text: panel.directory ? "All changes" : panel.selection ? "‹ Features" : "By feature"
                enabled: panel.byFeature || panel.session.fields.length > 0
                hint: !enabled ? "This profile has no saved changes." : panel.directory ? "Review all changes together." : "Group changes by device and feature."
                onClicked: {
                    if (panel.selection) panel.selection = "";
                    else panel.byFeature = !panel.byFeature;
                }
            }
            Cap {
                id: revert
                objectName: "clearFeature"
                visible: !!panel.selection && (!panel.group || !!panel.group.feature)
                width: 95
                height: 34
                size: 13
                enabled: !!panel.group?.feature && panel.session.saved
                text: panel.group ? "Clear " + panel.rows.length : "Cleared"
                hint: !panel.session.saved ? "Check the profile storage error before clearing changes." : panel.group ? "Remove " + panel.group.label + " changes on " + panel.session.unitName(panel.group.device, true)
                    + " in " + panel.session.profile.title + ". " + panel.impact : "No changes to clear."
                onClicked: if (panel.group?.feature) panel.session.clearStored(panel.group.keys)
            }
            Cap {
                objectName: "undoChanges"
                width: 74
                height: 34
                size: 13
                text: "Undo"
                enabled: panel.session.history.length > 0
                hint: panel.session.undoHint
                onClicked: panel.session.undo()
            }
        }
    }
    Ink {
        visible: !panel.changes && (panel.section === 2 || list.count > 0)
        x: 16
        y: panel.horizontal ? 124 : parent.height - 76
        width: panel.controls - 32
        height: 62
        color: "#b8c6cc"
        font.pixelSize: 13
        wrapMode: Text.WordWrap
        text: panel.section === 2 ? (panel.session.defaults
            ? "Choose Desktop or a game to lock its settings. Defaults stay editable."
            : "Locked settings use and edit one profile everywhere. Unlock to restore each profile’s own settings.")
            : panel.session.defaults ? "Reset restores the built-in value. Desktop and games follow shared values unless overridden." : "Keep protects this value from future changes to Defaults. Inherit follows Defaults again."
    }
}
