pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

Item {
    id: panel
    required property Session session
    signal back()
    signal edit(int index)
    readonly property var host: session.host
    readonly property var group: session.variant
    readonly property var titles: host.titles
    readonly property var profiles: session.variants
    property int chosen: session.current
    readonly property var choice: profiles[chosen] ?? ({})
    property bool copying: false
    property bool creating: false
    property bool confirming: false
    readonly property bool nested: creating || confirming || copying
    readonly property bool ready: rows.currentIndex >= 0 && rows.model[rows.currentIndex] === chosen
    readonly property string selectionHint: !rows.count ? "No matching profiles. Change the search."
        : !ready ? "Press Enter or click the highlighted profile to select it." : ""
    readonly property string roleBlock: selectionHint || (choice.disabled ? "Enable this profile first." : "")
    property string previousFilter: ""
    property int copyRow: -1
    property string sourceTitle: ""
    property string destinationTitle: ""
    property string disabling: ""
    property string error: ""
    readonly property int space: copying ? 0 : (4 - Math.min(4, group.count ?? 1)) * 48
    implicitHeight: creating ? 346 : confirming ? 308 : 452 - space
    readonly property string target: [titles[group.owner], ...(group.ids ?? [])].join(" · ")
    readonly property string note: {
        if (error) return error;
        if (copying) return "Pick a profile to copy. Only its own changes will be copied.";
        if (selectionHint) return selectionHint;
        if (session.switchingStatus) return session.switchingStatus;
        if (choice.disabled) return "Disabled for switching. Enable to use or pin this profile.";
        if (session.confirmedPin) return session.confirmedPin + " is pinned across games.";
        if (group.paused) return "Switching is paused. Resume it in Edit for this game.";
        if (!group.ids?.length) return "Manual switching. Set a Steam or app ID in Edit to match this game.";
        if (!host.demo && !host.following) return "Turn on Follow games in Settings to use automatic switching.";
        if (!host.demo && !host.listening) return "Waiting for KWin. You can still pin a profile.";
        return "The game loads the selected profile. If it’s disabled or deleted, the default takes over.";
    }
    function description(index, routeTag) {
        const item = profiles[index];
        if (!item) return "";
        if (index === host.desktop) return "When no game matches";
        const tags = [];
        if (copying) {
            if (item.owner !== index) tags.push(titles[item.owner]);
            tags.push(item.ids?.join(" · ") || "Manual");
            if (item.disabled) tags.push("Disabled");
            return tags.join("   ·   ");
        }
        if (routeTag) tags.push(routeTag);
        if (index === session.current) tags.push("Editing");
        if (item.disabled) tags.push("Disabled");
        if (index === item.selected && item.count > 1) tags.push("Game choice");
        if (index === item.owner) tags.push("Default");
        return tags.join("   ·   ") || "Variant";
    }
    function reveal(target = chosen) {
        Qt.callLater(() => {
            const index = rows.model.indexOf(target);
            scroll.interrupt();
            rows.currentIndex = rows.count ? Math.max(0, index) : -1;
            if (rows.currentIndex >= 0) rows.positionViewAtIndex(rows.currentIndex, ListView.Contain);
        });
    }
    function goBack() {
        error = "";
        if (creating || confirming) {
            creating = confirming = false;
            reveal(copying ? copyRow : chosen);
        } else if (copying) {
            copying = false;
            search.text = previousFilter;
            reveal();
        } else {
            back();
            return;
        }
        search.forceActiveFocus(Qt.BacktabFocusReason);
    }
    function pick(index) {
        if (index < 0 || index >= rows.count) return;
        error = "";
        if (copying) {
            copyRow = rows.model[index];
            begin(copyRow);
            return;
        }
        chosen = rows.model[index];
        rows.currentIndex = index;
    }
    function begin(copy) {
        sourceTitle = titles[copy] ?? "";
        destinationTitle = titles[group.owner];
        error = "";
        creating = true;
        name.text = copy < 0 ? "" : session.copyTitle(sourceTitle);
        name.forceActiveFocus();
        name.selectAll();
    }
    function create() {
        if (!name.text.trim() || !session.saved) return;
        const source = sourceTitle ? titles.indexOf(sourceTitle) : -1;
        if ((sourceTitle && source < host.desktop) || titles[group.owner] !== destinationTitle) {
            error = "The source or destination changed. Cancel and choose the profiles again.";
            return;
        }
        const id = host.addVariant(name.text, group.owner, source);
        if (id < 0) {
            error = id === -1 ? "Choose a unique profile name." : "Cannot save this profile. Check the original and try again.";
            return;
        }
        creating = false;
        copying = false;
        search.clear();
        error = "";
        chosen = id;
        reveal();
        search.forceActiveFocus(Qt.TabFocusReason);
    }
    function apply(action) {
        if (action === "disable" && !confirming &&
                (chosen === group.selected || titles[chosen] === host.pinned || titles[chosen] === session.confirmedPin)) {
            disabling = titles[chosen];
            confirming = true;
            cancelKey.forceActiveFocus(Qt.TabFocusReason);
            return;
        }
        if (confirming && titles[chosen] !== disabling) {
            confirming = false;
            error = "The profile changed. Choose it again.";
            return;
        }
        confirming = false;
        error = host.setVariant(chosen, action) ? "" : "Could not save the selection. Try again.";
        reveal();
        search.forceActiveFocus(Qt.TabFocusReason);
    }
    Component.onCompleted: {
        reveal();
        search.forceActiveFocus(Qt.TabFocusReason);
    }
    Ink {
        y: 0
        stamp: true
        width: parent.width
        height: 22
        text: panel.creating ? "New variant" : panel.copying ? "Copy from" : "Variants   /   " + panel.group.count + (panel.group.count === 1 ? " profile" : " profiles")
    }
    Ink {
        y: 24
        width: parent.width
        height: 25
        display: true
        font.pixelSize: 15
        text: panel.target
        Help { text: panel.target }
    }
    component Field: C.TextField {
        width: parent.width
        height: 39
        leftPadding: 11
        rightPadding: 11
        selectByMouse: true
        font.family: "Lato"
        font.pixelSize: 15
        color: "#b9f5ea"
        selectionColor: "#336f66"
        selectedTextColor: "#ffffff"
        placeholderTextColor: "#90bcb4"
        background: Well { radius: 5; base: "#112529" }
    }
    Item {
        visible: !panel.creating && !panel.confirming
        anchors.fill: parent
        Field {
            id: search
            objectName: "variantSearch"
            y: 55
            placeholderText: panel.copying ? "Search all profiles" : "Find a variant"
            onTextChanged: {
                scroll.resetPosition();
                if (text || panel.copying) rows.currentIndex = 0;
                else panel.reveal();
            }
            onAccepted: panel.pick(rows.currentIndex)
            Keys.onDownPressed: scroll.step(1)
            Keys.onUpPressed: scroll.step(-1)
        }
        ListView {
            id: rows
            objectName: "variantRows"
            y: 102
            width: parent.width
            height: panel.copying ? 245 : 192 - panel.space
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: {
                const q = search.text.trim().toLowerCase();
                return panel.titles.map((_, i) => i).filter(i => {
                    const item = panel.profiles[i];
                    if (i === 0 || !item || (!panel.copying && item.owner !== panel.group.owner)) return false;
                    return panel.titles[i].toLowerCase().includes(q) ||
                        (panel.copying && item.ids?.some(id => id.toLowerCase().includes(q)));
                }).sort((a, b) => {
                    const rank = i => panel.profiles[i].disabled ? 2 : !panel.copying && i === panel.group.selected ? 0 : 1;
                    return rank(a) - rank(b) || panel.titles[a].localeCompare(panel.titles[b]);
                });
            }
            delegate: C.AbstractButton {
                id: row
                required property int index
                required property int modelData
                readonly property string label: panel.titles[modelData] ?? ""
                readonly property string summary: panel.description(modelData, profile.routeTag)
                objectName: "variant_" + modelData
                width: rows.width - scroll.gutter
                height: 48
                hoverEnabled: true
                Accessible.name: label + " · " + summary
                Accessible.description: (!panel.copying && panel.chosen === modelData ? "Selected row\n" : "")
                    + lamps.description
                Help { text: row.Accessible.name + "\n" + row.Accessible.description }
                ProfileState {
                    id: profile
                    session: panel.session
                    profileIndex: row.modelData
                }
                StateLamps {
                    id: lamps
                    objectName: "variantLamps_" + row.modelData
                    marks: profile.marks
                    activityHint: profile.activityHint
                    customHint: profile.customHint
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    y: 5
                }
                onClicked: panel.pick(index)
                background: Rectangle {
                    color: row.hovered ? "#53626b" : row.index === rows.currentIndex ? "#44585a" : "#262e34"
                    border.color: row.index === rows.currentIndex ? "#87afab" : "#414a51"
                    radius: 4
                }
                contentItem: Item {
                    Column {
                        x: 12
                        width: parent.width - 46
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Ink { width: parent.width; text: row.label }
                        Ink { width: parent.width; text: row.summary; font.pixelSize: 13; color: "#bfced3" }
                    }
                    Ink {
                        visible: !panel.copying && panel.chosen === row.modelData
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        height: parent.height
                        text: "✓"
                        color: "#ffb37d"
                        font.pixelSize: 20
                    }
                }
            }
            Ink { visible: rows.count === 0; text: "No matches"; anchors.centerIn: parent }
        }
        ListScroll { id: scroll; view: rows }
        Ink {
            objectName: "variantStatus"
            y: panel.copying ? 355 : 302 - panel.space
            width: parent.width
            height: 44
            wrapMode: Text.WordWrap
            font.pixelSize: 14
            color: panel.error ? "#ffb37d" : "#cbd8dc"
            text: panel.note
            Help { text: panel.note }
        }
        Row {
            y: 351 - panel.space
            visible: !panel.copying
            enabled: panel.ready
            spacing: 6
            Cap {
                objectName: "useVariant"
                text: latched ? "Game choice" : "Use for game"
                width: 132
                enabled: !panel.choice.disabled && !latched
                latched: panel.chosen === panel.group.selected
                hint: panel.roleBlock || (latched ? "This profile is already the game choice. A pin takes priority."
                    : "Choose this profile when the game matches. A global pin still takes priority.")
                onClicked: panel.apply("use")
            }
            Cap {
                objectName: "defaultVariant"
                text: latched ? "Default" : "Make default"
                width: 130
                latched: panel.chosen === panel.group.owner
                enabled: !panel.choice.disabled && !latched
                hint: panel.roleBlock || (latched ? "This is the fallback when the game choice is unavailable."
                    : "Choose the fallback without changing which profile is in use.")
                onClicked: panel.apply("default")
            }
            Cap {
                objectName: "toggleVariant"
                width: 116
                enabled: panel.chosen !== panel.group.owner
                text: panel.choice.disabled ? "Enable" : "Disable"
                hint: panel.selectionHint || (!enabled ? "Make another profile the default first."
                    : panel.choice.disabled ? "Allow this profile to be selected or pinned again."
                    : "Exclude this profile from switching. Keep its edits and locks.")
                onClicked: panel.apply(panel.choice.disabled ? "enable" : "disable")
            }
        }
        Row {
            y: 401 - panel.space
            spacing: 6
            Cap {
                width: panel.copying ? 390 : 86
                objectName: "variantBack"
                text: "Back"
                onClicked: panel.goBack()
            }
            Cap {
                visible: !panel.copying
                objectName: "newVariant"
                width: 83
                text: "New"
                hint: "Start with inherited settings only."
                onClicked: panel.begin(-1)
            }
            Cap {
                visible: !panel.copying
                objectName: "copyVariant"
                width: 105
                text: "Copy from…"
                hint: "Copy the saved changes from another profile into this game."
                onClicked: {
                    panel.previousFilter = search.text;
                    panel.copying = true;
                    search.clear();
                    search.forceActiveFocus();
                    scroll.resetPosition();
                }
            }
            Cap {
                visible: !panel.copying
                objectName: "editVariant"
                width: 98
                text: "Edit"
                ivory: enabled
                enabled: panel.ready
                hint: panel.selectionHint || "Edit the selected profile without activating it."
                onClicked: panel.edit(panel.chosen)
            }
        }
    }
    Column {
        visible: panel.creating || panel.confirming
        width: parent.width
        y: panel.confirming ? 58 : 68
        spacing: panel.confirming ? 8 : 12
        Ink {
            width: parent.width
            height: 42
            wrapMode: Text.WordWrap
            text: panel.confirming ? "Disable " + panel.disabling + "?"
                : !panel.sourceTitle ? "Start with Defaults" : "Copy changes from " + panel.sourceTitle
            Help { text: parent.truncated ? parent.text : "" }
        }
        Field {
            id: name
            objectName: "variantName"
            visible: panel.creating
            maximumLength: 80
            placeholderText: "Profile name"
            onTextEdited: panel.error = ""
            onAccepted: panel.create()
        }
        Ink {
            objectName: "variantNotice"
            width: parent.width
            height: 80
            wrapMode: Text.WordWrap
            color: panel.error ? "#ffb37d" : "#cbd8dc"
            text: panel.error || (panel.confirming
                ? "Any pin on this profile will be cleared. The default takes over if this was selected for the game. Its changes and shared locks are kept."
                : "This profile shares the game’s matching IDs. Its settings follow Defaults until overridden. Select Use for game to activate it automatically.")
        }
        Row {
            spacing: 8
            Cap {
                id: cancelKey
                width: 190
                objectName: "cancelVariant"
                text: "Cancel"
                onClicked: panel.goBack()
            }
            Cap {
                objectName: "saveVariant"
                width: 190
                text: panel.confirming ? "Disable" : "Create"
                ivory: enabled && !panel.confirming
                orange: panel.confirming
                enabled: panel.confirming || (!!name.text.trim() && panel.session.saved)
                onClicked: {
                    if (panel.confirming)
                        panel.apply("disable");
                    else
                        panel.create();
                }
            }
        }
    }
}
