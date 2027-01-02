pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: prefs
    readonly property alias hints: tip
    HelpTip { id: tip; frame: prefs }
    required property Window editor
    required property Session session
    required property var host
    property int page: 0
    property bool checking: false
    readonly property string gameId: session.variant.ids?.[0] ?? ""
    // Variants share the same grant. A pin alone cannot identify the
    // foreground process that is allowed to send SDK frames.
    readonly property string activeGameId: session.variants[host.titles.indexOf(host.active)]?.ids?.[0] ?? ""
    readonly property string sdkRouteHint: {
        if (session.switchingStatus) return session.switchingStatus
        if (!host.following) return "Turn on Follow games in General, even for a pinned profile."
        if (!host.listening) return "Waiting for KWin to report the game in focus."
        if (activeGameId !== gameId && host.activePinned) return "Unpin the other profile in Active."
        return ""
    }
    readonly property bool canCheck: visible && page === 2 && !host.demo && !host.loading
                                     && !!gameId && !session.builtInGame(gameId)
    readonly property string checkProfile: session.profile.title
    onCanCheckChanged: if (!canCheck) checking = false
    onCheckProfileChanged: checking = false
    onGameIdChanged: checking = false
    readonly property var guideTopics: ["settings", "alerts", "gameAccess", "diagnostics", "receivers"]
    readonly property bool reviewingReceivers: visible && page === 4
    onReviewingReceiversChanged: if (host) host.watchReceivers(reviewingReceivers)
    readonly property bool recording: !!diagnostics.item?.recording
    objectName: "settingsWindow"
    title: "Crosspoint settings"
    transientParent: editor
    color: "transparent"
    background: null
    flags: Qt.Window | Qt.FramelessWindowHint
    width: 758
    height: 420
    minimumWidth: 758
    maximumWidth: 758
    minimumHeight: 420
    maximumHeight: 420
    font: editor.font
    onVisibleChanged: if (visible) host.checkLogin()
    onActiveChanged: if (active) host.checkLogin()
    Shortcut {
        sequence: "F1"
        onActivated: prefs.editor.openGuide(prefs.guideTopics[prefs.page])
    }
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (prefs.checking) prefs.checking = false
            else prefs.close()
        }
    }
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: prefs.close()
    }
    Shell {
        anchors.fill: parent
    }
    Item {
        height: 65
        width: parent.width
        TitleDrag { anchors.fill: parent }
        Emblem {
            x: 46
            y: 16
            scale: .8
        }
        Ink {
            x: 95
            height: parent.height
            text: "SETTINGS"
            font.italic: true
            font.weight: Font.Black
            font.pixelSize: 22
        }
        Row {
            x: 205
            y: 15
            spacing: 5
            Accessible.role: Accessible.PageTabList
            Repeater {
                id: tabs
                model: [
                    ["General", 77, "Startup, closing the editor and automatic profile switching."],
                    ["Notifications", 105, "Choose which events appear on your desktop."],
                    ["Games", 69, "Choose which games can control live keyboard lighting."],
                    ["Diagnostics", 98, "Check live device access or record a short history of state changes."],
                    ["Receivers", 88, "Check mouse and keyboard receiver firmware and compare pairings with devices detected by Linux."]
                ]
                delegate: Cap {
                    required property int index
                    required property var modelData
                    objectName: "settings" + modelData[0]
                    width: modelData[1]
                    height: 38
                    text: modelData[0]
                    hint: modelData[2]
                    latched: prefs.page === index
                    Accessible.role: Accessible.PageTab
                    Accessible.selected: latched
                    function selectTab(i) {
                        const target = tabs.itemAt(i);
                        if (!target) return;
                        prefs.page = i;
                        target.forceActiveFocus(Qt.TabFocusReason);
                    }
                    onClicked: prefs.page = index
                    Keys.onRightPressed: selectTab(index + 1)
                    Keys.onLeftPressed: selectTab(index - 1)
                }
            }
        }
        Cap {
            objectName: "closeSettings"
            anchors.right: parent.right
            anchors.rightMargin: 47
            y: 15
            height: 38
            width: 36
            symbol: "×"
            size: 21
            ink: "#ffb08d"
            Accessible.name: "Close settings"
            hint: "Close settings · Ctrl+W"
            onClicked: prefs.close()
        }
        Trim {
            y: 64
            x: 4
            width: parent.width - 8
        }
    }
    component Toggle: Cap {
        required property bool available
        required property string caption
        required property string help
        required property bool value
        property bool login: false
        property string legend: ""
        property bool known: login ? prefs.host.loginKnown : prefs.host.settingsReady
        readonly property bool pending: login ? prefs.host.loginPending : prefs.host.loading
        readonly property string status: login && prefs.host.loginWriting ? "Saving…"
            : !known && pending ? (login ? "Checking…" : "Loading…")
            : !known ? (login ? "Retry" : "Unavailable")
            : value ? "On" : "Off"
        hint: prefs.host.demo ? "Desktop settings are unavailable in sample mode."
            : !available && prefs.page === 1 && prefs.host.settingsReady ? "Turn on desktop notifications to change this setting." : help
        width: 85
        height: 43
        enabled: available && !prefs.host.demo && (login ? !pending : known)
        latched: known && value
        text: legend || (!known && !login && !pending ? "—" : status)
        // A progress label is still useful while the key is disabled.
        opacity: enabled || pending ? 1 : .75
        ink: ivory ? "#1c2124" : enabled || pending ? "#eeeade" : "#bdc8ce"
        Accessible.name: caption + ", " + status
        Accessible.role: Accessible.CheckBox
        Accessible.checkable: true
        Accessible.checked: latched
    }
    component Option: Item {
        id: line
        required property string label
        required property string hint
        required property bool value
        required property string control
        property bool available: true
        property bool known: prefs.host.settingsReady
        property bool headset: false
        property bool compact: false
        signal change(bool enabled)
        width: parent.width
        height: compact ? 51 : 87
        Column {
            x: 17
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - (line.headset ? 235 : 139)
            spacing: line.compact ? 1 : 3
            Ink {
                width: parent.width
                text: line.label
                color: line.available ? "#f4efe2" : "#a3afb5"
                font.weight: Font.Black
                font.pixelSize: 17
            }
            Ink {
                width: parent.width
                wrapMode: Text.WordWrap
                maximumLineCount: line.compact ? 1 : 2
                text: line.hint
                color: line.available ? "#c6d0d5" : "#929fa6"
                font.pixelSize: 14
            }
        }
        Toggle {
            login: line.control === "login"
            known: login ? prefs.host.loginKnown : line.known
            available: line.available
            value: line.value
            legend: line.headset ? "Surround" : ""
            objectName: line.control
            caption: line.headset ? "Surround notifications" : line.label
            help: login && !prefs.host.loginKnown && !prefs.host.loginPending ? "Check the Plasma Autostart entry again."
                : line.headset ? "Show confirmed surround and bypass changes." : line.hint
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            onClicked: line.change(!line.value)
        }
    }
    component Game: Option {
        compact: true
        required property string appId
        required property bool linked
        value: prefs.host.gameLighting[appId] === true
        available: prefs.host.gameLighting.enabled && !prefs.host.loading && !prefs.host.linking
        hint: {
            if (prefs.host.saveFailed) return "Changes are unsaved. Retry in the editor to apply them."
            if (prefs.host.linking) return "Updating the game connection…"
            if (prefs.host.gameLinks[appId] === false) return "Invalid link. Choose Disconnect in Keys → Games → Setup."
            if (!prefs.host.gameLighting.enabled) return "Game lighting is paused. Your choice is saved."
            if (!value) return "Game events are blocked. Your profile lighting stays on."
            if (!linked) return "No connection. Choose Connect in Keys → Games → Setup."
            if (!prefs.host.connected) return "Waiting for the Crosspoint service."
            return prefs.session.feedStatus(appId) || "Linked. Activate the game profile and apply lighting."
        }
        onChange: enable => prefs.host.setGameLighting(appId, enable)
    }
    component Alert: Option {
        required property string category
        height: 64
        value: prefs.host.alerts[category]
        available: category === "desktop" || prefs.host.alerts.desktop
        onChange: enable => prefs.host.setAlert(category, enable)
    }
    Well {
        visible: prefs.page < 3
        x: 28
        y: 84
        width: parent.width - 56
        height: 269
        Column {
            visible: prefs.page === 0
            x: 3
            y: 3
            width: parent.width - 6
            Option {
                label: "Start at login"
                hint: "Start Crosspoint in the system tray when you sign in."
                control: "login"
                value: prefs.host.atLogin
                onChange: enable => prefs.host.loginKnown ? prefs.host.setAtLogin(enable) : prefs.host.checkLogin()
            }
            Trim {
                width: parent.width
            }
            Option {
                label: "Close to tray"
                hint: prefs.session.closeHint
                control: "closeToTray"
                known: prefs.session.preferencesKnown
                available: prefs.host.settingsReady && !prefs.host.serviceStopped
                value: prefs.host.closeToTray
                onChange: enable => prefs.host.setCloseToTray(enable)
            }
            Trim {
                width: parent.width
            }
            Option {
                label: "Follow games"
                hint: prefs.session.followHint
                control: "autoSwitch"
                known: prefs.session.preferencesKnown
                available: prefs.session.canRoute
                value: prefs.host.automatic
                onChange: enable => prefs.host.follow(enable)
            }
        }
        Column {
            visible: prefs.page === 1
            x: 3
            y: 4
            width: parent.width - 6
            Alert {
                label: "Desktop notifications"
                hint: value ? "Pause alerts without changing your choices." : "Resume alerts with your saved choices."
                control: "alertDesktop"
                category: "desktop"
            }
            Trim {}
            Alert {
                label: "Mouse changes"
                hint: "Show confirmed DPI and report rate changes."
                control: "alertDpi"
                category: "dpi"
            }
            Trim {}
            Alert {
                label: "Low battery"
                hint: "Warn at 30% and 15% while discharging."
                control: "alertBattery"
                category: "battery"
            }
            Trim {}
            Alert {
                id: output
                label: "Headset output"
                hint: "Choose which changes to show."
                control: "alertSurround"
                category: "surround"
                headset: true
                Toggle {
                    available: output.available
                    objectName: "alertEQ"
                    caption: "EQ notifications"
                    help: "Show confirmed changes to the output EQ preset."
                    anchors.right: parent.right
                    anchors.rightMargin: 109
                    anchors.verticalCenter: parent.verticalCenter
                    legend: "EQ"
                    value: prefs.host.alerts.equalizer
                    onClicked: prefs.host.setAlert("equalizer", !latched)
                }
            }
        }
        Flickable {
            id: permissions
            objectName: "gamePermissions"
            visible: prefs.page === 2 && !prefs.checking
            anchors.fill: parent
            anchors.margins: 3
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: permissionRows.height
            Column {
                id: permissionRows
                width: permissions.width - permissionScroll.gutter
                Option {
                    compact: true
                    label: "Allow game lighting"
                    control: "gameLightingMaster"
                    value: prefs.host.gameLighting.enabled
                    available: !prefs.host.loading && !prefs.host.linking
                    hint: "Let games control keyboards with live lighting. Turn off to pause all games."
                    onChange: enable => prefs.host.setGameLighting("enabled", enable)
                }
                Trim { width: parent.width }
                Repeater {
                    objectName: "registeredGames"
                    model: prefs.session.integrations
                    Column {
                        required property var modelData
                        id: source
                        width: parent.width
                        Game {
                            label: source.modelData.name
                            control: "gameLighting_" + appId
                            appId: source.modelData.appId
                            linked: prefs.host.gameLinks[appId] === true
                        }
                        Trim { width: parent.width }
                    }
                }
                Option {
                    compact: true
                    label: "Allow LED SDK"
                    control: "gameLightingSdkMaster"
                    value: prefs.host.gameLighting.sdk
                    available: prefs.host.gameLighting.enabled && !prefs.host.loading && !prefs.host.linking
                    hint: !prefs.host.gameLighting.enabled ? "Game lighting is paused. Your choice is saved."
                        : "Pause or resume all SDK games. Built-in integrations use separate connections."
                    onChange: enable => prefs.host.setGameLighting("sdk", enable)
                }
                Trim { width: parent.width }
                Option {
                    readonly property string gameId: prefs.gameId
                    readonly property bool builtIn: prefs.session.builtInGame(gameId)
                    compact: true
                    label: "LED SDK" + (gameId && !builtIn ? " · " + prefs.session.profile.title : " · Edited game")
                    control: "gameLightingSdk"
                    value: !!gameId && prefs.host.ledGames[gameId] === true
                    available: !!gameId && !builtIn && prefs.host.gameLighting.enabled
                               && prefs.host.gameLighting.sdk && !prefs.host.loading && !prefs.host.linking && !prefs.host.demo
                    hint: {
                        if (prefs.host.saveFailed) return "Changes are unsaved. Retry in the editor to apply them."
                        if (!prefs.host.gameLighting.enabled) return "Game lighting is paused. Your choice is saved."
                        if (!prefs.host.gameLighting.sdk) return "LED SDK is paused. Saved game permissions stay in place."
                        if (!gameId || builtIn) return "Edit another game profile with an application ID to allow SDK lighting."
                        if (!value) return "Allow local apps to send key colors while this game has focus."
                        if (prefs.host.connected && prefs.activeGameId === gameId) {
                            if (!prefs.session.currentOutput) return prefs.session.outputWait
                            const report = prefs.session.feedStatus("sdk")
                            if (report) return report
                        }
                        return prefs.sdkRouteHint || "Choose Apply lighting on the keyboard, then focus this game."
                    }
                    onChange: enable => prefs.host.setLedGame(prefs.session.current, gameId, enable)
                }
            }
        }
        ListScroll {
            id: permissionScroll
            view: permissions
        }
        Loader {
            anchors.fill: parent
            active: prefs.checking && prefs.canCheck
            sourceComponent: LedSetup {
                host: prefs.host
                routeHint: prefs.sdkRouteHint
                profile: prefs.session.current
                title: prefs.checkProfile
                gameId: prefs.gameId
            }
        }
    }
    Loader {
        id: diagnostics
        anchors.fill: parent
        anchors.leftMargin: 28
        anchors.rightMargin: 28
        anchors.topMargin: 84
        anchors.bottomMargin: 14
        active: prefs.visible
        visible: prefs.page === 3
        sourceComponent: Diagnostics { host: prefs.host }
    }
    Loader {
        x: 28
        y: 84
        width: parent.width - 56
        height: parent.height - y - 14
        active: prefs.reviewingReceivers
        sourceComponent: Receivers { host: prefs.host }
    }
    Cap {
        id: checkButton
        objectName: "gameLightingCheck"
        visible: prefs.canCheck
        x: guideButton.x - width - 8
        y: guideButton.y
        width: 134
        height: guideButton.height
        text: prefs.checking ? "‹ Games" : "Check setup…"
        hint: prefs.checking ? "Return to game lighting permissions."
            : "Check the LED SDK files for the edited game without changing its permissions."
        onClicked: prefs.checking = !prefs.checking
    }
    Cap {
        id: guideButton
        objectName: "settingsGuide"
        visible: prefs.page < 3
        x: parent.width - width - 46
        y: 365
        width: 134
        height: 36
        text: "Device guide"
        hint: "Open help for these settings and explore the selected device. F1"
        onClicked: prefs.editor.openGuide(prefs.guideTopics[prefs.page])
    }
    Ink {
        id: feedback
        visible: prefs.page < 3
        x: 48
        width: (checkButton.visible ? checkButton.x : guideButton.x) - x - 8
        y: 355
        height: 54
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        font.pixelSize: 14
        readonly property string problem: (prefs.page === 0 ? prefs.host.loginError : "") || prefs.host.error
        Help { text: feedback.truncated ? feedback.text : "" }
        color: problem ? "#ffb082" : "#bfc9d0"
        text: problem || (prefs.host.demo ? "Sample mode leaves desktop settings unchanged."
            : prefs.checking ? "Read-only check. Lighting permissions stay unchanged."
            : prefs.canCheck ? "LED SDK lighting requires a compatible runtime in the game’s Wine or Proton prefix."
            : prefs.page === 2 ? "Connect built-in games in Keys → Games. Other games need a compatible LED SDK runtime."
            : prefs.page === 1 ? "Plasma shows these alerts. Device permissions stay unchanged."
            : "Ctrl+Q quits Crosspoint and stops profile switching.")
    }
}
