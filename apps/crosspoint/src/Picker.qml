pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C
import Reliquary.Desktop

FloatingPanel {
    id: picker
    required property Session session
    property bool devices: false
    property var naming: null
    readonly property bool canFilter: devices && session.absentCount > 0 && session.deviceCount > 0
    property bool showOffline: false
    function deviceDetail(device) {
        const access = !device.online && session.rememberedAccess(device);
        if (device.rememberedOnly || access) {
            const link = device.link ? device.link + " · " : "";
            return link + (access ? "Offline · Saved " + access : "Offline · No saved access");
        }
        const details = [device.kind];
        if (device.model && device.name !== device.model)
            details.push(device.model);
        details.push(session.connectionLabel(device));
        return details.join(" · ");
    }
    function startRename(index) {
        if (!devices || index < 0 || index >= rows.count)
            return;
        const target = session.roster.find(d => d.uid === rows.model[index]);
        if (!target || target.provisional) return;
        naming = target;
        deviceName.text = naming.name;
        renameError.text = "";
        deviceName.forceActiveFocus();
        deviceName.selectAll();
    }
    function endRename() {
        naming = null;
        search.forceActiveFocus();
    }
    function saveDeviceName(value) {
        const id = naming.uid;
        const error = session.host.renameDevice(id, value);
        if (error) {
            renameError.text = error;
            return;
        }
        endRename();
        search.clear();
        rows.currentIndex = rows.model.indexOf(id);
        rows.positionViewAtIndex(rows.currentIndex, ListView.Contain);
    }
    property bool creating: false
    property bool variants: false
    property bool backups: false
    readonly property bool canGroup: !devices && session.game
    function profileDetail(i) {
        if (i === 0) return "Shared by Desktop and all games";
        if (i === session.host.desktop) return "When no game matches";
        const group = session.variants[i];
        if (!group) return "";
        if (choosingDestination)
            return (group.count === 1 ? "1 profile" : group.count + " profiles") + "   ·   "
                + (group.ids?.join(" · ") || "Manual");
        const detail = [];
        if (group.disabled) detail.push("Disabled");
        if (group.count > 1) {
            if (group.selected === i) detail.push("Game choice");
            if (group.owner === i) detail.push("Default");
            else detail.push(session.host.titles[group.owner]);
        }
        if (group.paused) detail.push("Paused");
        detail.push(group.ids?.join(" · ") || "Manual");
        return detail.join(" · ");
    }
    property int editing: -1
    property string originalTitle: ""
    property string copySource: ""
    property string destination: ""
    property bool choosingDestination: false
    readonly property bool duplicating: creating && copySource !== ""
    readonly property bool intoGame: duplicating && destination !== ""
    readonly property int destinationIndex: intoGame ? session.host.titles.indexOf(destination) : -1
    readonly property int copyFrom: duplicating ? session.host.titles.indexOf(copySource) : -1
    signal showLibrary(bool add)
    property bool addingInstalled: false
    readonly property ProfileVariants variantPage: groupPanel.item as ProfileVariants
    readonly property bool variantStep: variants && !!variantPage?.nested
    closePolicy: addingInstalled ? C.Popup.NoAutoClose : choosingDestination || confirming || variantStep
        ? C.Popup.CloseOnPressOutside : C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutside
    Shortcut {
        enabled: picker.visible && !picker.addingInstalled && (picker.choosingDestination || picker.confirming || picker.variantStep)
        sequence: "Escape"
        onActivated: if (picker.variantStep) picker.variantPage.goBack(); else picker.backToDraft()
    }
    ListModel { id: extras }
    function describeMatches() {
        problem.text = intoGame ? "Use this game’s IDs and switching settings. The selected profile stays the same."
            : editing >= 0 && session.variant.count > 1
            ? "IDs and switching apply to all " + session.variant.count + " profiles for this game. Renaming affects only this profile."
            : duplicating ? "Copy overrides only. Shared values still follow Defaults."
            : editing < 0 ? "Leave the IDs empty for manual switching."
            : "Any listed ID can activate this profile. Leave all blank for manual switching.";
    }
    function identifiers() {
        const result = [match.text];
        for (let i = 0; i < extras.count; ++i)
            result.push(extras.get(i).appId);
        return result;
    }
    readonly property bool hasMatches: identifiers().some(id => id.trim().length > 0)
    function correctId(row) {
        if (row > 0) {
            aliases.currentIndex = row - 1;
            aliases.positionViewAtIndex(row - 1, ListView.Contain);
        }
        const field = row === 0 ? match : (aliases.currentItem as ExtraId)?.input;
        field?.forceActiveFocus();
        field?.selectAll();
    }
    function addId(id) {
        describeMatches();
        if (id && !match.text.trim()) {
            match.text = id;
            return;
        }
        extras.append({ appId: id });
        aliases.currentIndex = extras.count - 1;
        Qt.callLater(() => {
            aliasScroll.interrupt();
            aliases.positionViewAtEnd();
            if (!id)
                (aliases.currentItem as ExtraId)?.input.forceActiveFocus();
        });
    }
    function browseInstalled(add) {
        addingInstalled = add;
        if (!add) close();
        showLibrary(add);
    }
    function returnToGame(game) {
        if (!addingInstalled) return;
        addingInstalled = false;
        match.forceActiveFocus();
        if (game) addId(game.id);
    }
    property bool confirming: false
    property bool switchingPaused: false
    readonly property bool managing: creating && editing >= 0
    readonly property var selected: devices ? session.selectedUid : choosingDestination ? destinationIndex : session.current
    width: 418
    height: {
        if (naming) return 202;
        if (backups) return ((backupPanel.item as ProfileBackups)?.implicitHeight ?? 453) + 28;
        if (variants) return (variantPage?.implicitHeight ?? 452) + 28;
        if (!creating || choosingDestination)
            return Math.min(parent.height - y - 24, 84 + Math.max(1, Math.min(7, rows.count)) * 52
                            + (devices ? 0 : choosingDestination ? 51 : 102));
        if (confirming) return 222;
        if (intoGame) return 246;
        return (managing ? 344 : duplicating ? 342 : 292) + (extras.count ? Math.min(extras.count, 2) * 48 + 8 : 0);
    }
    component Field: C.TextField {
        width: parent.width
        height: 42
        leftPadding: 12
        rightPadding: 36
        color: "#b9f5ea"
        font.family: "Lato"
        font.pixelSize: 16
        selectByMouse: true
        selectionColor: "#336f66"
        selectedTextColor: "#ffffff"
        placeholderTextColor: "#90bcb4"
        background: Well {
            radius: 5
            base: "#112529"
        }
    }
    function choose(i) {
        if (i < 0 || i >= rows.count)
            return;
        if (choosingDestination) {
            chooseDestination(rows.model[i]);
            return;
        }
        if (devices) {
            const index = session.roster.findIndex(d => d.uid === rows.model[i]);
            if (index < 0) return;
            session.selectDevice(index);
        } else
            session.choose(rows.model[i]);
        close();
    }
    function browseDestinations() {
        choosingDestination = true;
        search.clear();
        search.forceActiveFocus();
        const row = rows.model.indexOf(destinationIndex);
        rows.currentIndex = row < 0 ? 0 : row;
        rows.positionViewAtIndex(rows.currentIndex, ListView.Contain);
    }
    function chooseDestination(index) {
        if (index !== -1 && session.variants[index]?.owner !== index) return;
        destination = index < 0 ? "" : session.host.titles[index];
        backToDraft();
    }
    function backToDraft() {
        const fromList = choosingDestination;
        choosingDestination = confirming = false;
        describeMatches();
        if (fromList) targetKey.forceActiveFocus(Qt.TabFocusReason);
        else name.forceActiveFocus();
    }
    function chooseInstalled(game) {
        const existing = session.libraryProfile(game.id);
        if (existing < 0) {
            open();
            begin(-1, game.title, game.id);
            return;
        }
        session.choose(existing);
        close();
    }
    function begin(index, title, id, copy = -1) {
        confirming = false;
        editing = index;
        originalTitle = session.host.titles[index] ?? "";
        extras.clear();
        if (index >= 0)
            for (const extra of session.host.matchIds(index).slice(1))
                extras.append({ appId: extra });
        copySource = session.host.titles[copy] ?? "";
        destination = session.host.titles[session.variants[copy]?.owner] ?? "";
        switchingPaused = index >= 0 && session.host.paused(index);
        name.text = title;
        match.text = id;
        creating = true;
        describeMatches();
        name.forceActiveFocus();
        name.selectAll();
    }
    function clear() {
        naming = null;
        creating = false;
        choosingDestination = false;
        copySource = destination = "";
        variants = false;
        backups = false;
        addingInstalled = false;
        confirming = false;
        search.clear();
        search.forceActiveFocus();
        showOffline = devices && session.absent(session.selectedDevice);
        rows.currentIndex = rows.model.indexOf(selected);
        rows.positionViewAtIndex(rows.currentIndex, ListView.Center);
    }
    function create() {
        if (!session.saved || choosingDestination)
            return;
        if ((editing >= 0 && (session.current !== editing || session.host.titles[editing] !== originalTitle)) ||
                (duplicating && copyFrom < session.host.desktop)) {
            problem.text = "The original profile changed. Reopen it before continuing.";
            return;
        }
        if (confirming) {
            if (session.removeProfile())
                close();
            else
                problem.text = "Could not remove this profile.";
            return;
        }
        if (intoGame && session.variants[destinationIndex]?.owner !== destinationIndex) {
            problem.text = "The destination changed. Choose the game again.";
            return;
        }
        const previous = editing >= 0 ? session.host.titles[editing] : "";
        const reply = intoGame ? {result: session.host.addVariant(name.text, destinationIndex, copyFrom)}
                               : session.host.submitGame(name.text, identifiers(), editing, copyFrom, switchingPaused);
        const result = reply.result;
        if (result < 0) {
            if (reply.row !== undefined)
                correctId(reply.row);
            if (result === -3 && reply.owner) {
                problem.text = "This ID already belongs to " + reply.owner + ".";
                return;
            }
            problem.text = ["Choose a unique profile name", "Enter a Steam ID or application ID",
                            "This app already has a profile", "Cannot save this profile",
                            "The same application ID appears twice.",
                            "Use separate profiles for games with built-in lighting.",
                            "Crosspoint keeps the previous profile. Enter the game's window ID."][-result - 1];
            return;
        }
        if (editing >= 0) {
            session.followRename(result, previous);
            session.reloadProfile(result);
        } else
            session.choose(result);
        close();
    }
    onOpened: {
        if (devices)
            session.host.refresh();
        clear();
    }
    contentItem: Item {
        Loader {
            id: backupPanel
            anchors.fill: parent
            active: picker.backups
            sourceComponent: ProfileBackups {
                session: picker.session
                onBack: picker.clear()
                onDone: picker.close()
            }
        }
        Loader {
            id: groupPanel
            anchors.fill: parent
            active: picker.variants
            sourceComponent: ProfileVariants {
                session: picker.session
                onBack: picker.clear()
                onEdit: index => {
                    picker.session.choose(index);
                    picker.close();
                }
            }
        }
        Column {
            anchors.fill: parent
            visible: picker.creating && !picker.choosingDestination
            spacing: 8
            Ink {
                stamp: true
                width: parent.width
                text: picker.confirming ? "Delete profile?" : picker.managing ? "Edit game profile"
                    : picker.duplicating ? "Copy   /   " + picker.copySource : "New game profile"
                Help { text: parent.truncated ? parent.text : "" }
            }
            Well {
                visible: picker.confirming
                width: parent.width
                height: 42
                Ink {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    text: picker.originalTitle
                    display: true
                    Help { text: parent.truncated ? parent.text : "" }
                }
            }
            Field {
                id: name
                visible: !picker.confirming
                objectName: "gameName"
                placeholderText: picker.intoGame ? "Profile name" : "Game name"
                maximumLength: 80
                onTextEdited: picker.describeMatches()
                onAccepted: if (picker.intoGame) targetKey.forceActiveFocus(Qt.TabFocusReason); else match.forceActiveFocus()
            }
            Cap {
                id: targetKey
                visible: picker.duplicating
                objectName: "copyDestination"
                width: parent.width
                height: 42
                text: "To   /   " + (picker.destination || "New game") + "   ▾"
                hint: picker.intoGame ? "Copy to " + picker.destination + " or choose another game."
                                      : "Create a new game or choose an existing one."
                onClicked: picker.browseDestinations()
            }
            Field {
                id: match
                visible: !picker.confirming && !picker.intoGame
                objectName: "match"
                placeholderText: "Steam ID or application ID (optional)"
                maximumLength: 128
                onTextEdited: picker.describeMatches()
                onAccepted: if (!picker.confirming) picker.create()
            }
            Item {
                visible: extras.count > 0 && !picker.confirming && !picker.intoGame
                width: parent.width
                height: Math.min(2, extras.count) * 48
                ListView {
                    id: aliases
                    objectName: "alternateIds"
                    anchors.fill: parent
                    model: extras
                    contentHeight: extras.count * 48
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: ExtraId {}
                    component ExtraId: Item {
                        id: extraRow
                        required property int index
                        required property string appId
                        readonly property alias input: field
                        width: aliases.width - (extras.count > 2 ? 14 : 0)
                        height: 48
                        Field {
                            id: field
                            objectName: "extraId_" + extraRow.index
                            text: extraRow.appId
                            width: parent.width - 86
                            rightPadding: 10
                            placeholderText: "Another Steam or application ID"
                            maximumLength: 128
                            onTextEdited: {
                                extras.setProperty(extraRow.index, "appId", text);
                                picker.describeMatches();
                            }
                            onAccepted: picker.create()
                        }
                        Cap {
                            objectName: "removeId_" + extraRow.index
                            width: 78
                            height: 42
                            anchors.right: parent.right
                            text: "Remove"
                            size: 13
                            hint: "Stop matching this ID when the profile is saved."
                            onClicked: {
                                extras.remove(extraRow.index);
                                picker.describeMatches();
                            }
                        }
                    }
                }
                ListScroll { id: aliasScroll; view: aliases }
            }
            Row {
                visible: !picker.confirming && !picker.intoGame
                spacing: 8
                Cap {
                    width: 190
                    height: 38
                    objectName: "addId"
                    text: "Add ID"
                    hint: "Match another Steam ID or application ID from KWin."
                    onClicked: picker.addId("")
                }
                Cap {
                    width: 190
                    height: 38
                    objectName: "addInstalledId"
                    text: "From installed"
                    hint: "Add a matching Steam game or desktop app to this profile."
                    onClicked: picker.browseInstalled(true)
                }
            }
            Ink {
                id: problem
                objectName: "profileProblem"
                Help { text: problem.text }
                width: parent.width
                height: picker.confirming ? 60 : 41
                wrapMode: Text.WordWrap
                font.pixelSize: 14
                color: "#eedac0"
            }
            Row {
                visible: picker.managing && !picker.confirming
                spacing: 8
                Cap {
                    width: 190
                    objectName: "pauseGame"
                    enabled: !picker.confirming && picker.hasMatches
                    text: latched ? "Resume switching" : "Pause switching"
                    hint: "Save to change automatic switching. Manual pinning still works."
                    latched: picker.hasMatches && picker.switchingPaused
                    onClicked: picker.switchingPaused = !picker.switchingPaused
                }
                Cap {
                    width: 190
                    readonly property bool protectedDefault: picker.session.variant.count > 1 && picker.session.variant.owner === picker.session.current
                    enabled: !picker.confirming && !protectedDefault
                    objectName: "deleteGame"
                    text: protectedDefault ? "Default profile" : "Delete profile…"
                    hint: protectedDefault ? "Choose a different default in Variants before deleting this profile." : "Remove this profile and its overrides."
                    onClicked: {
                        picker.confirming = true;
                        problem.text = picker.session.variant.count > 1
                            ? "Delete this profile and release its locks? Other profiles and game IDs stay in place."
                            : "Delete this profile and its overrides? Its locks will be released.";
                        cancel.forceActiveFocus(Qt.TabFocusReason);
                    }
                }
            }
            Row {
                spacing: 8
                Cap {
                    id: cancel
                    width: 190
                    objectName: "cancelGame"
                    text: "Cancel"
                    onClicked: picker.confirming ? picker.backToDraft() : picker.clear()
                }
                Cap {
                    width: 190
                    objectName: "create"
                    text: picker.confirming ? "Delete" : picker.duplicating ? "Copy" : picker.editing < 0 ? "Create" : "Save"
                    enabled: (picker.confirming || name.text.trim() !== "") && picker.session.saved
                    ivory: enabled && !picker.confirming
                    orange: picker.confirming
                    onClicked: picker.create()
                }
            }
        }
        Column {
            anchors.fill: parent
            visible: !!picker.naming
            spacing: 10
            Ink {
                width: parent.width
                height: 26
                stamp: true
                text: "Device name   /   " + (picker.naming?.model ?? "")
            }
            Field {
                id: deviceName
                objectName: "deviceName"
                maximumLength: 21
                rightPadding: 66
                placeholderText: "Name this device"
                Accessible.name: "Device name"
                onTextEdited: renameError.text = ""
                onAccepted: if (saveName.enabled) picker.saveDeviceName(text)
                Ink {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    height: parent.height
                    display: true
                    text: deviceName.text.trim().length + "/21"
                    font.pixelSize: 12
                }
            }
            Item {
                width: parent.width
                height: 36
                Ink {
                    anchors.fill: parent
                    visible: !renameError.text
                    text: picker.naming?.identified === false
                        ? "Saved for this model on this USB port, across profiles."
                        : "Saved on this PC for this device across all profiles."
                    color: "#bfced3"
                    font.pixelSize: 14
                    wrapMode: Text.WordWrap
                }
                Ink {
                    id: renameError
                    objectName: "deviceNameError"
                    anchors.fill: parent
                    color: "#ffb37d"
                    wrapMode: Text.WordWrap
                }
            }
            Row {
                spacing: 8
                Cap {
                    objectName: "resetDeviceName"
                    text: "Use model name"
                    hint: "Remove the local name and use " + (picker.naming?.model ?? "the model name")
                    width: 152
                    height: 40
                    enabled: !!picker.naming && !!picker.session.host.savedDeviceName(picker.naming.uid)
                    onClicked: picker.saveDeviceName("")
                }
                Cap {
                    objectName: "cancelDeviceName"
                    text: "Cancel"
                    width: 104
                    height: 40
                    onClicked: picker.endRename()
                }
                Cap {
                    id: saveName
                    objectName: "saveDeviceName"
                    text: "Save"
                    width: 118
                    height: 40
                    enabled: !!picker.naming && deviceName.text.trim().length > 0 &&
                             deviceName.text.trim().normalize() !== picker.naming.name.normalize()
                    ivory: enabled
                    onClicked: picker.saveDeviceName(deviceName.text)
                }
            }
        }
        Item {
            anchors.fill: parent
            visible: picker.choosingDestination || (!picker.creating && !picker.variants && !picker.backups && !picker.naming)
            Cap {
                id: savedDevices
                objectName: "savedDevices"
                anchors.right: parent.right
                visible: picker.canFilter
                width: 113
                height: 42
                text: "Offline (" + picker.session.absentCount + ")"
                latched: picker.showOffline
                hint: "Include disconnected devices and saved keyboard permissions."
                onClicked: {
                    picker.showOffline = !picker.showOffline;
                    rows.currentIndex = Math.max(0, rows.model.indexOf(picker.selected));
                    search.forceActiveFocus();
                }
            }
            Field {
                id: search
                width: parent.width - (picker.canFilter ? savedDevices.width + 7 : 0)
                objectName: picker.devices ? "deviceSearch" : "gameSearch"
                placeholderText: picker.devices ? (picker.canFilter ? "Find a device" : "Find a device or connection")
                    : picker.choosingDestination ? "Find a destination by game, profile or ID" : "Find a profile"
                onTextChanged: {
                    scroll.resetPosition();
                    rows.currentIndex = 0;
                }
                onAccepted: picker.choose(rows.currentIndex)
                Keys.onPressed: event => {
                    if (picker.devices && event.key === Qt.Key_F2) {
                        event.accepted = true;
                        picker.startRename(rows.currentIndex);
                    }
                }
                Keys.onDownPressed: scroll.step(1)
                Keys.onUpPressed: scroll.step(-1)
                Ink {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    display: true
                    text: rows.count
                    font.pixelSize: 13
                }
            }
            ListView {
                id: rows
                objectName: picker.devices ? "deviceRows" : "profileRows"
                anchors.fill: parent
                anchors.topMargin: 52
                anchors.bottomMargin: picker.devices ? 4 : picker.choosingDestination ? 55 : 106
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                property var names: picker.devices ? picker.session.roster.map(d => [d.name, picker.deviceDetail(d)]) : picker.session.host.titles.map((t, i) => [t, picker.profileDetail(i)])
                // Keep keyboard focus on a device through hotplug and filtering.
                // A new search deliberately starts at the best match.
                model: []
                property string previousSearch: ""
                function searchKey(value) {
                    return (picker.devices ? value.normalize() : value).toLowerCase();
                }
                readonly property var matches: {
                    // A description mentioning Desktop must never outrank the
                    // Desktop profile itself when pressing Enter after a search.
                    const q = searchKey(search.text.trim());
                    const exact = [], titles = [], details = [];
                    const siblings = new Set();
                    if (picker.choosingDestination && q) {
                        const groups = picker.session.variants;
                        for (let i = picker.session.host.desktop + 1; i < names.length; ++i)
                            if (groups[i] && searchKey(names[i][0]).includes(q))
                                siblings.add(groups[i].owner);
                    }
                    for (let i = 0; i < names.length; i++) {
                        if (picker.choosingDestination && picker.session.variants[i]?.owner !== i)
                            continue;
                        const device = picker.devices ? picker.session.roster[i] : null;
                        if (picker.devices && (!device || (picker.canFilter && !picker.showOffline && picker.session.absent(device))))
                            continue;
                        const key = device ? device.uid : i;
                        const name = searchKey(names[i][0]);
                        const modelName = device?.model?.toLowerCase();
                        if (name === q || modelName === q)
                            exact.push(key);
                        else if (name.includes(q) || modelName?.includes(q))
                            titles.push(key);
                        else if (siblings.has(i) || names[i][1].toLowerCase().includes(q) || device?.kind?.toLowerCase().includes(q))
                            details.push(key);
                    }
                    return exact.concat(titles, details);
                }
                onMatchesChanged: {
                    const preserve = picker.devices && previousSearch === search.text && model?.length > 0;
                    previousSearch = search.text;
                    if (model && matches.length === model.length && matches.every((v, i) => v === model[i]))
                        return;
                    // If the highlighted device left, Enter must not select
                    // whichever device happens to have taken its place.
                    const next = preserve ? matches.indexOf(model[currentIndex]) : matches.length ? 0 : -1;
                    scroll.interrupt();
                    model = matches;
                    currentIndex = next;
                }
                delegate: C.AbstractButton {
                    id: row
                    objectName: picker.choosingDestination ? "destination_" + sourceIndex : ""
                    required property var modelData
                    required property int index
                    width: rows.width - scroll.gutter
                    height: 52
                    hoverEnabled: true
                    readonly property int sourceIndex: picker.devices ? picker.session.roster.findIndex(d => d.uid === modelData) : modelData
                    readonly property var details: rows.names[sourceIndex] ?? ["", ""]
                    // Keep volatile labels out of rows.names. A new route
                    // must not change which search result Enter will open.
                    readonly property string summary: {
                        if (picker.devices || picker.choosingDestination) return details[1];
                        return [profile.routeTag, profile.editing ? "Editing" : "", details[1]].filter(Boolean).join(" · ");
                    }
                    Accessible.name: details[0] + ", " + summary
                    Accessible.description: picker.choosingDestination
                        ? (picker.selected === modelData ? "Current destination" : "Choose this game")
                        : lamps.description
                    Help { text: row.Accessible.name + "\n" + row.Accessible.description }
                    ProfileState {
                        id: profile
                        session: picker.session
                        profileIndex: picker.devices ? -1 : row.sourceIndex
                    }
                    StateLamps {
                        id: lamps
                        visible: !picker.choosingDestination
                        objectName: (picker.devices ? "deviceLamps_" : "profileLamps_") + row.sourceIndex
                        marks: picker.devices ? picker.session.marks("", row.modelData) : profile.marks
                        activityHint: picker.devices ? "" : profile.activityHint
                        customHint: picker.devices ? "" : profile.customHint
                        anchors.right: parent.right
                        anchors.rightMargin: picker.devices ? 58 : 18
                        y: 5
                    }
                    onClicked: picker.choose(index)
                    background: Rectangle {
                        radius: 4
                        color: row.hovered ? "#53626b" : row.index === rows.currentIndex ? "#44585a" : "#262e34"
                        border.color: row.index === rows.currentIndex ? "#87afab" : "#414a51"
                    }
                    contentItem: Item {
                        Column {
                            x: 14
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - (picker.devices ? 92 : 54)
                            spacing: 2
                            Ink {
                                width: parent.width
                                text: row.details[0]
                                font.pixelSize: 16
                            }
                            Ink {
                                width: parent.width
                                objectName: (picker.devices ? "deviceDetail_" : "profileDetail_") + row.sourceIndex
                                text: row.summary
                                color: "#bfced3"
                                font.pixelSize: 13
                            }
                        }
                        Ink {
                            visible: picker.selected === row.modelData
                            anchors.right: parent.right
                            anchors.rightMargin: picker.devices ? 54 : 14
                            anchors.verticalCenter: parent.verticalCenter
                            text: "✓"
                            color: "#ffb37d"
                            font.pixelSize: 20
                        }
                        Cap {
                            visible: picker.devices && row.sourceIndex >= 0 && !picker.session.roster[row.sourceIndex]?.provisional
                            objectName: "renameDevice_" + row.sourceIndex
                            anchors.right: parent.right
                            anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            width: 38
                            height: 34
                            size: 19
                            symbol: "✎"
                            Accessible.name: "Rename " + row.details[0]
                            hint: Accessible.name + " · F2"
                            onClicked: picker.startRename(row.index)
                        }
                    }
                }
            }
            ListScroll { id: scroll; view: rows }
            Ink {
                visible: rows.count === 0
                anchors.centerIn: rows
                text: "No matches"
            }
            Cap {
                visible: picker.canGroup && !picker.choosingDestination
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 54
                width: 251
                height: 40
                objectName: "variants"
                text: "Variants   /   " + picker.session.profile.title
                hint: "Create or choose another profile for this game. All variants share its matching IDs."
                onClicked: picker.variants = true
            }
            Cap {
                visible: !picker.devices && !picker.choosingDestination
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 54
                anchors.right: parent.right
                width: picker.canGroup ? 133 : parent.width
                height: 40
                objectName: "backups"
                text: "Backups…"
                hint: "Save or restore this profile’s own changes. Copies can be used in another game."
                onClicked: picker.backups = true
            }
            Row {
                visible: picker.choosingDestination
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 4
                spacing: 8
                Cap {
                    width: 190
                    objectName: "cancelDestination"
                    text: "Back"
                    onClicked: picker.backToDraft()
                }
                Cap {
                    width: 190
                    objectName: "newDestination"
                    text: "New game…"
                    hint: "Set new matching IDs or leave them empty for manual switching."
                    onClicked: picker.chooseDestination(-1)
                }
            }
            Row {
                visible: !picker.devices && !picker.choosingDestination
                spacing: 5
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 4
                Cap {
                    text: "New"
                    objectName: "newGame"
                    width: 58
                    size: 13
                    hint: "Create a profile with shared defaults."
                    onClicked: picker.begin(-1, search.text, "")
                }
                Cap {
                    text: "Installed…"
                    objectName: "installedGames"
                    width: 84
                    size: 13
                    hint: "Find Steam games and desktop applications."
                    onClicked: picker.browseInstalled(false)
                }
                Cap {
                    text: "Edit"
                    objectName: "matchGame"
                    width: 57
                    size: 13
                    hint: "Rename, edit matching IDs, pause or delete the current game profile."
                    enabled: picker.session.game
                    onClicked: picker.begin(picker.session.current, picker.session.profile.title, picker.session.host.match(picker.session.current))
                }
                Cap {
                    text: "Duplicate"
                    width: 88
                    size: 13
                    objectName: "duplicateGame"
                    enabled: !picker.session.defaults
                    hint: "Copy this profile’s overrides into an existing or new game."
                    onClicked: picker.begin(-1, picker.session.copyTitle(picker.session.profile.title), "", picker.session.current)
                }
                Cap {
                    objectName: "resetProfile"
                    hint: enabled ? "Clear this profile’s saved changes, including hidden ones. Locks stay in place. Undo with Ctrl+Z." : "There are no changes in this profile."
                    text: "Reset all"
                    width: 81
                    size: 13
                    enabled: picker.session.customized
                    onClicked: {
                        picker.session.replace({}, true);
                        picker.close();
                    }
                }
            }
        }
    }
}
