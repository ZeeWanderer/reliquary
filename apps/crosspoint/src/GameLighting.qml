pragma ComponentBehavior: Bound
import QtQuick
import "Keys.js" as Legends

FloatingPanel {
    id: panel
    required property Session session
    readonly property var host: session.host
    property int selected: 0
    readonly property var game: session.integrations[selected]
    readonly property string appId: game.appId
    readonly property var sourceMarks: session.integrations.map(app => session.gameMarks(app.appId))
    readonly property string gameName: game.name
    readonly property string shortName: game.shortName
    readonly property int targetIndex: session.eventProfile(appId)
    readonly property bool editing: session.current === targetIndex
    readonly property bool linked: host.gameLinks[appId] === true
    readonly property bool invalidLink: host.gameLinks[appId] === false
    readonly property bool canDisconnect: linked || invalidLink
    property string binding: ""
    function assign(code) {
        if (!binding || !editing || !session.layout.some(key => key.code === code))
            return;
        session.change(binding, code);
        binding = "";
    }
    function selectGame(index) {
        page = 0;
        scene = 0;
        binding = "";
        reviewSource = "";
        issue = "";
        selected = index;
        elapsed = 0;
        optionScroll.resetPosition();
    }
    property string reviewSource: ""
    readonly property bool reviewing: reviewSource === appId && editing && page === 0
    readonly property bool canChangeLink: !host.demo && !host.saving && !host.loading
    onInvalidLinkChanged: reviewSource = ""
    onLinkedChanged: reviewSource = ""
    onEditingChanged: reviewSource = ""
    property int page: 0
    property int scene: 0
    property int elapsed: 0
    property string issue: ""
    property string pendingAppId: ""
    Connections {
        target: panel.host
        function onLinkReady(message) {
            if (panel.pendingAppId === panel.appId)
                panel.issue = message;
            panel.pendingAppId = "";
        }
    }
    signal manageAccess()
    signal mix(string field, string color)
    readonly property var pages: game.pages
    readonly property var preview: visible ? host.gamePreview(session.edits, scene, elapsed, appId) : ({})
    readonly property bool permitted: !!host.gameLighting.enabled && !!host.gameLighting[appId]
    readonly property string report: linked && permitted ? session.feedStatus(appId) : ""
    readonly property bool receiving: !!report && !!host.output.gameReceiving
    readonly property string status: {
        if (binding) return "Press a key or click it above for " + session.title(binding) + ". Escape cancels. This changes only the light."
        if (!editing) return "Open the game profile to change its lighting."
        if (invalidLink) return "Invalid link. Disconnect in Setup before reconnecting."
        if (!session.lit) return "Turn on lighting and raise brightness to see effects."
        if (host.demo) return "Sample device · Preview only"
        if (!host.gameLighting.enabled) return "Game lighting is paused. Resume it in Permissions."
        if (!host.gameLighting[appId]) return "Allow " + shortName + " lighting in Permissions."
        if (!linked) return "Preview only · Connect " + shortName + " to receive game events."
        if (session.variant.disabled) return "Enable this profile in Variants to use it."
        if (session.variant.paused) return "Resume switching for this game in Edit."
        if (session.variant.selected !== session.current && host.active !== session.profile.title)
            return "Choose Use for game in Variants or pin this profile."
        if (!session.live) return "Apply lighting for this keyboard."
        if (host.active !== session.profile.title) {
            if (session.switchingStatus) return session.switchingStatus
            if (host.activePinned) return "Unpin the other profile or pin this one."
            if (!host.following) return "Use Follow games or pin this profile."
            return host.listening ? "Switch to " + shortName + " to start game lighting."
                                  : "Waiting for KWin. You can still pin this profile."
        }
        if (!report) return "Waiting for live lighting"
        if (receiving && !session.gameColors)
            return "Receiving " + shortName + " updates. No game colors on this keyboard."
        return report
    }
    width: 910
    height: 496
    onAboutToShow: selectGame(Math.max(0, session.integrations.findIndex(app => session.current === session.eventProfile(app.appId))))
    onClosed: {
        binding = "";
        reviewSource = "";
    }
    onPageChanged: {
        optionScroll.resetPosition();
        binding = "";
        reviewSource = "";
        issue = "";
    }
    onSceneChanged: elapsed = 0
    Timer {
        running: panel.visible && panel.session.lit && !!panel.preview.delay
        interval: panel.preview.delay || 1000
        repeat: true
        onTriggered: panel.elapsed = (panel.elapsed + interval) % 28000
    }
    Connections {
        target: panel.session
        function onSelectedUidChanged() { panel.close(); }
        function onCurrentChanged() { panel.reviewSource = ""; }
    }
    contentItem: Item {
        Item {
            id: capture
            Keys.onPressed: event => {
                if (!panel.binding)
                    return;
                event.accepted = true;
                if (event.isAutoRepeat)
                    return;
                if (event.key === Qt.Key_Escape)
                    panel.binding = "";
                else if (event.key !== Qt.Key_Shift)
                    panel.assign(Legends.legend(event.key));
            }
        }
        Choice {
            x: 2
            width: 215
            height: 39
            objectName: "lightingGame"
            enabled: !panel.host.saving && !panel.host.loading
            labels: panel.session.integrations.map(app => app.name)
            branchMarks: panel.sourceMarks
            current: panel.selected
            hint: "Choose a game to configure. Open the list to see which game is lighting this keyboard."
            onChosen: index => panel.selectGame(index)
        }
        Ink {
            x: 236
            width: 396
            height: 39
            text: panel.editing ? panel.session.profile.title + "   /   " + panel.session.selectedDevice.name : panel.session.selectedDevice.name
            color: "#c6d0d3"
        }
        Cap {
            x: 644
            width: 130
            height: 39
            objectName: "gamePermissions"
            text: "Permissions"
            hint: "Open Settings to pause game lighting or change access for each game."
            onClicked: panel.manageAccess()
        }
        Cap {
            x: 784
            width: 96
            height: 39
            objectName: "csDone"
            text: "Done"
            onClicked: panel.close()
        }
        Well {
            x: 2
            y: 53
            width: 490
            height: 399
            base: "#10161a"
            Ink {
                x: 18
                y: 16
                width: 190
                height: 42
                text: "Match preview"
                stamp: true
            }
            Choice {
                x: 236
                y: 16
                width: 236
                height: 42
                objectName: "scene"
                labels: panel.game.scenes
                current: panel.scene
                hint: "Try a sample game event here without changing the live keyboard."
                onChosen: index => panel.scene = index
            }
            Board {
                x: 14
                y: 83
                width: 462
                session: panel.session
                brightness: panel.session.intensity
                wave: -1
                mode: "off"
                accent: "#ffffff"
                decay: 0
                enabled: !!panel.binding
                onGameKey: code => panel.assign(code)
                gameColors: panel.preview.colors ?? ({})
            }
            Ink {
                x: 19
                y: 308
                objectName: "gameConnectionStatus"
                width: 452
                height: 72
                text: panel.issue || panel.status
                color: panel.issue || (panel.editing && panel.invalidLink && !panel.binding) ? "#ffad78"
                    : panel.editing && !panel.binding && panel.receiving && (panel.sourceMarks[panel.selected] & 1) ? "#94eed8" : "#c6d0d3"
                font.pixelSize: 15
                wrapMode: Text.WordWrap
                maximumLineCount: 3
            }
        }
        Item {
            x: 507
            y: 53
            width: 374
            height: 399
            Column {
                y: 96
                width: parent.width
                spacing: 22
                visible: !panel.editing
                Ink {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: panel.game.description
                }
                Cap {
                    objectName: "csEdit"
                    width: parent.width
                    text: panel.targetIndex < 0 ? "Create " + panel.shortName + " profile" : "Edit " + panel.host.titles[panel.targetIndex]
                    onClicked: {
                        let index = panel.targetIndex;
                        if (index < 0)
                            index = panel.host.addGame(panel.gameName, panel.appId);
                        if (index >= 0)
                            panel.session.choose(index);
                        panel.issue = panel.editing ? "" : index === -1 ? "Name in use. Assign Steam ID " + panel.appId + " to a profile in Edit." : "Could not open the profile.";
                    }
                }
            }
            Row {
                visible: panel.editing
                spacing: 5
                Repeater {
                    model: panel.game.tabs
                    NavigationKey {
                        required property int index
                        required property string modelData
                        // The resident reports the game, never individual events.
                        marks: panel.editing && panel.pages[index]?.some(field => panel.session.settingMarks(field) & 2) ? 2 : 0
                        width: Math.floor(379 / panel.game.tabs.length) - 5
                        size: panel.game.tabs.length > 4 ? 13 : 14
                        height: 42
                        text: modelData
                        latched: panel.page === index
                        objectName: "csTab" + index
                        onClicked: panel.page = index
                    }
                }
            }
            Flickable {
                id: options
                objectName: "gameOptions"
                visible: panel.editing
                width: parent.width
                y: 60
                height: (linkArea.visible ? linkArea.y - 5 : parent.height) - y
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentWidth: width
                contentHeight: rows.height
                Column {
                    id: rows
                    width: options.width - optionScroll.gutter
                    spacing: 6
                    Repeater {
                        objectName: "gameOptionRows"
                        model: panel.editing ? panel.pages[panel.page] : []
                        Item {
                            id: line
                            required property string modelData
                            readonly property var value: panel.session.edits[modelData]
                            readonly property bool threshold: panel.game.thresholds.includes(modelData)
                            readonly property bool keyField: panel.game.keyFields.includes(modelData)
                            readonly property bool swatch: !keyField && typeof value === "string"
                            readonly property int custom: panel.session.settingMarks(modelData) & 2
                            width: rows.width
                            height: threshold ? 86 : keyField ? 47 : 57
                            Ink {
                                width: 170 - optionScroll.gutter
                                height: 45
                                text: panel.session.title(line.modelData)
                            }
                            NavigationKey {
                                marks: line.threshold ? -1 : line.custom
                                x: 175 - optionScroll.gutter
                                width: 106
                                height: 45
                                visible: !line.threshold
                                objectName: line.modelData
                                latched: line.value === true || panel.binding === line.modelData
                                text: panel.binding === line.modelData ? "Press key" : panel.session.format(line.modelData, line.value)
                                size: 13
                                hint: line.keyField ? "Choose a key to light. Game controls stay unchanged." :
                                      (line.swatch ? "Edit " : "Toggle ") + panel.session.title(line.modelData)
                                onClicked: {
                                    if (line.keyField) {
                                        panel.binding = panel.binding === line.modelData ? "" : line.modelData;
                                        if (panel.binding)
                                            capture.forceActiveFocus();
                                    } else if (line.swatch)
                                        panel.mix(line.modelData, line.value);
                                    else
                                        panel.session.change(line.modelData, !line.value);
                                }
                                Rectangle {
                                    visible: line.swatch
                                    x: 10
                                    y: 32 + parent.travel
                                    width: 86
                                    height: 5
                                    radius: 2
                                    color: line.swatch ? line.value : "transparent"
                                    border.color: "#171d23"
                                }
                            }
                            Ink {
                                id: thresholdLabel
                                x: 175 - optionScroll.gutter
                                width: 106
                                height: 45
                                visible: line.threshold
                                text: panel.game.comparison + Math.round(slider.item?.preview ?? 0) + "%"
                                display: true
                                font.pixelSize: 14
                                Loader {
                                    id: thresholdState
                                    active: line.threshold
                                    x: parent.width - width - 6
                                    y: 3
                                    sourceComponent: StateLamps {
                                        objectName: "thresholdState_" + line.modelData
                                        marks: line.custom
                                    }
                                }
                                Help {
                                    companion: slider.item
                                    text: thresholdState.item?.description ?? ""
                                }
                            }
                            SettingSource {
                                session: panel.session
                                setting: line.modelData
                                x: 290 - optionScroll.gutter
                                y: 5
                                width: 84
                                height: 35
                            }
                            Loader {
                                id: slider
                                active: line.threshold
                                y: 42
                                width: line.width
                                sourceComponent: Fader {
                                    objectName: "limit_" + line.modelData
                                    valueLabel: thresholdLabel
                                    Accessible.name: panel.session.title(line.modelData)
                                    Accessible.description: thresholdState.item?.description ?? ""
                                    destination: panel.session.settingDestination(line.modelData) + "/" + panel.appId
                                    acceptedValue: line.value
                                    onCommit: level => panel.session.change(line.modelData, Math.round(level))
                                }
                            }
                        }
                    }
                }
            }
            ListScroll {
                id: optionScroll
                view: options
            }
            Item {
                id: linkArea
                y: 199
                width: parent.width
                visible: panel.editing && panel.page === 0
                // The original key's entire opening becomes non-interactive
                // during review. A second press there cannot apply or cancel.
                Row {
                    visible: panel.reviewing
                    spacing: 10
                    Cap {
                        objectName: "cancelGameLink"
                        width: 110
                        text: "Cancel"
                        onClicked: panel.reviewSource = ""
                    }
                    Cap {
                        objectName: "confirmGameLink"
                        width: linkArea.width - 120
                        enabled: panel.canChangeLink && panel.reviewing
                        text: (panel.canDisconnect ? "Confirm disconnect " : "Confirm connect ") + panel.shortName
                        orange: true
                        onClicked: {
                            if (!panel.reviewing) return;
                            panel.pendingAppId = panel.reviewSource;
                            panel.reviewSource = "";
                            panel.host.requestLink(!panel.canDisconnect, panel.pendingAppId);
                        }
                    }
                }
                Ink {
                    objectName: "gameLinkHelp"
                    y: panel.reviewing ? 60 : 0
                    width: parent.width
                    height: 122
                    wrapMode: Text.WordWrap
                    text: panel.invalidLink ? "Disconnect removes the invalid link from Crosspoint. The game file will be kept."
                        : panel.linked && panel.reviewing ? "Stop receiving updates from " + panel.shortName +
                            ". Crosspoint removes its game configuration file only if it hasn’t changed."
                        : panel.linked && !panel.permitted ? "The connection is saved. Resume lighting in Permissions."
                        : panel.linked && !panel.session.currentOutput ? panel.session.outputWait
                        : panel.receiving ? "To pause " + panel.shortName + " lighting and keep the connection, use Permissions."
                        : panel.linked ? panel.game.linkedHint : panel.game.connectHint
                }
                Cap {
                    objectName: "csLink"
                    visible: !panel.reviewing
                    enabled: panel.canChangeLink
                    y: 142
                    width: parent.width
                    text: panel.host.demo ? "Unavailable in demo" : panel.canDisconnect ? "Disconnect" : "Connect " + panel.shortName
                    hint: panel.host.demo ? "Sample devices cannot edit game files." : "Review the change for " + panel.shortName + "."
                    onClicked: panel.reviewSource = panel.appId
                }
            }
        }
    }
}
