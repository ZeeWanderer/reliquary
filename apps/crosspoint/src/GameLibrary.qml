pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Dialogs as Native

Item {
    id: panel
    required property Session session
    required property bool adding
    required property bool blocked
    property bool writing: false
    readonly property var host: session.host
    readonly property var catalog: host.catalog
    readonly property var game: catalog.selected
    readonly property bool showing: (Window.window?.visible ?? false) && Window.window?.visibility !== Window.Minimized
    readonly property real pixelScale: Screen.devicePixelRatio
    onShowingChanged: if (!showing) catalog?.pictures?.clear()
    readonly property var sections: ["installed", "hidden", "excluded", "missing"]
    readonly property var orders: ["name", "reverse", "added", "lastPlayed"]
    property int section: 0
    property int order: 0
    property string source: ""
    property bool favoritesOnly: false
    property var tags: []
    property bool grid: true
    property string draft: ""
    property bool exclude: false
    readonly property bool manual: game.source === "Manual"
    property bool revealing: false
    readonly property bool editing: draft !== ""
    readonly property bool filtered: !!source || favoritesOnly || tags.length > 0
    readonly property int editTarget: session.libraryProfile(game.id)
    readonly property bool canEdit: catalog.writable && !catalog.busy && !!game.key
    readonly property bool canPick: !!game.id && !!game.installed && !section && !editing && !catalog.busy && !blocked
    signal picked(var game)
    signal back()

    function refresh() {
        catalog.filter(search.text, sections[section], source, favoritesOnly, tags, orders[order]);
    }
    function clearFilters() {
        source = "";
        favoritesOnly = false;
        tags = [];
        refresh();
    }
    function group(filter) {
        const id = filter.id;
        if (filter.kind === "source")
            source = source === id ? "" : id;
        else if (filter.kind === "favorite")
            favoritesOnly = !favoritesOnly;
        else
            tags = tags.includes(id) ? tags.filter(tag => tag !== id) : tags.concat([id]);
        refresh();
    }
    function pick() {
        if (canPick)
            picked(game);
        else if (manual && !game.id && !editing && !section && canEdit)
            editMatch();
    }
    function editMatch() {
        catalog.clearMessage();
        draft = "match";
        aliasField.text = game.id ?? "";
        aliasField.forceActiveFocus();
        aliasField.selectAll();
    }
    function move(step) {
        const next = Math.max(0, Math.min(catalog.cursor + step, catalog.count - 1));
        if (next === catalog.cursor) revealTitle();
        else catalog.select(next);
    }
    function revealTitle() {
        titleScroll.interrupt();
        if (catalog.cursor >= 0)
            titles.positionViewAtIndex(catalog.cursor, GridView.Contain);
    }
    function focusSearch() {
        if (editing) {
            if (draft === "rename" || draft === "match") aliasField.forceActiveFocus();
            return;
        }
        search.forceActiveFocus();
        search.selectAll();
    }
    function cancel() {
        if (writing) return;
        catalog.cancelPick();
        if (editing) catalog.clearMessage();
        draft = "";
        focusSearch();
    }
    Component.onCompleted: {
        refresh();
        catalog.open(false);
        search.forceActiveFocus();
    }
    Native.FileDialog {
        id: program
        objectName: "libraryFileDialog"
        property string replace: ""
        title: replace ? "Locate this program" : "Add a Linux executable or AppImage"
        onAccepted: panel.catalog.addProgram(selectedFile, replace)
    }
    Connections {
        target: panel.catalog
        function onRevealing(part) {
            panel.revealing = true;
            panel.section = panel.sections.indexOf(part);
            search.clear();
            panel.source = "";
            panel.favoritesOnly = false;
            panel.tags = [];
            panel.revealing = false;
            panel.focusSearch();
        }
        function onWindowPicked(id) {
            if (panel.draft !== "match") return;
            aliasField.text = id;
            aliasField.forceActiveFocus();
            aliasField.selectAll();
        }
        function onSavingChanged(saving) { panel.writing = saving; }
        function onSaved() {
            if (panel.editing) {
                panel.draft = "";
                panel.focusSearch();
            }
        }
        function onSelectionChanged() { panel.revealTitle(); }
    }
    component Poster: Rectangle {
        id: cover
        required property var title
        property bool detail: false
        property bool onscreen: true
        height: Math.round(width * 1.5)
        color: "#10181e"
        radius: 3
        border.color: "#0e1114"
        Rectangle {
            anchors.fill: parent
            anchors.margins: 2
            visible: !picture.ready
            radius: 2
            gradient: Gradient {
                GradientStop { position: 0; color: cover.title.source === "Steam" ? "#455e77" : "#466664" }
                GradientStop { position: 1; color: "#26323b" }
            }
            Ink {
                anchors.centerIn: parent
                width: parent.width - 3
                font.pixelSize: Math.round(cover.width * .53)
                horizontalAlignment: Text.AlignHCenter
                text: Array.from(cover.title.title ?? "")[0]?.toUpperCase() ?? ""
                color: "#d4e1df"
                Accessible.ignored: true
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height - 6
                width: parent.width - 8
                height: 1
                color: "#82a5a3"
            }
        }
        CatalogImage {
            id: picture
            objectName: cover.detail ? "libraryPoster" : "poster_" + (cover.title.key ?? "")
            anchors.fill: parent
            anchors.margins: 2
            visible: panel.showing && cover.onscreen
            collection: panel.catalog.pictures
            entry: cover.title.installed ? cover.title.key : ""
            icon: cover.title.icon ?? ""
            detail: cover.detail
            pixels: width * panel.pixelScale <= 96 ? 96 : width * panel.pixelScale <= 160 ? 160 : 256
        }
    }
    component Field: C.TextField {
        height: 42
        leftPadding: 12
        rightPadding: 12
        color: "#b9f5ea"
        font.family: "Lato"
        font.pixelSize: 16
        selectByMouse: true
        selectionColor: "#336f66"
        selectedTextColor: "#ffffff"
        placeholderTextColor: "#90bcb4"
        background: Well { radius: 6; base: "#112529" }
    }
    Row {
        spacing: 7
        enabled: !panel.editing
        Cap {
            width: 106
            height: 42
            objectName: "libraryBack"
            enabled: !panel.blocked && !panel.writing
            text: panel.adding ? "Back to edit" : "Profiles"
            hint: panel.adding ? "Return to the profile without adding an ID." : "Return to the profile list."
            onClicked: panel.back()
        }
        Choice {
            width: 125
            height: 42
            objectName: "librarySection"
            labels: ["Installed", "Hidden", "Excluded", "Missing"]
            current: panel.section
            hint: "Find installed titles, restore hidden or excluded games, or review missing entries."
            onChosen: index => {
                panel.section = index;
                search.clear();
                panel.clearFilters();
                search.forceActiveFocus();
            }
        }
        Field {
            id: search
            objectName: "gameSearch"
            width: panel.width - 711
            rightPadding: 52
            placeholderText: "Find title or ID"
            onTextChanged: if (!panel.revealing) panel.refresh()
            onAccepted: panel.pick()
            Keys.onDownPressed: panel.move(titles.columns)
            Keys.onUpPressed: panel.move(-titles.columns)
            Keys.onRightPressed: event => {
                if (cursorPosition === length && panel.grid && !selectedText) panel.move(1);
                else event.accepted = false;
            }
            Keys.onLeftPressed: event => {
                if (!cursorPosition && panel.grid && !selectedText) panel.move(-1);
                else event.accepted = false;
            }
            Ink {
                anchors.right: parent.right
                anchors.rightMargin: 11
                anchors.verticalCenter: parent.verticalCenter
                text: panel.catalog.count
                display: true
                font.pixelSize: 13
            }
        }
        Choice {
            width: 149
            height: 42
            objectName: "libraryOrder"
            labels: ["Title A–Z", "Title Z–A", "Recently added", "Recently played"]
            current: panel.order
            hint: "Sort titles. Recent play dates come from Steam."
            onChosen: index => { panel.order = index; panel.refresh(); }
        }
        Cap {
            width: 75
            height: 42
            objectName: "libraryGrid"
            latched: panel.grid
            text: panel.grid ? "Grid" : "List"
            hint: panel.grid ? "Switch to a single list." : "Arrange titles in a grid."
            onClicked: panel.grid = !panel.grid
        }
        Cap {
            objectName: "libraryAddProgram"
            width: 119
            height: 42
            text: "Add manually…"
            enabled: panel.catalog.writable && !panel.catalog.busy && !panel.host.demo
            hint: panel.host.demo ? "The demo uses sample titles only." :
                  "Choose a local Linux program to match with a profile."
            onClicked: { program.replace = ""; program.open(); }
        }
        Cap {
            width: 94
            height: 42
            objectName: "rescanLibrary"
            text: "Rescan"
            enabled: !panel.catalog.busy
            hint: "Refresh Steam games, desktop applications and manually added programs."
            onClicked: panel.catalog.open(true)
        }
    }
    Item {
        y: 56
        width: 174
        height: panel.height - 98
        enabled: !panel.editing
        ListView {
            id: groups
            objectName: "libraryFilters"
            width: parent.width
            height: parent.height - 49
            model: panel.catalog.facets
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            spacing: 5
            delegate: Cap {
                required property var modelData
                objectName: "filter_" + (modelData.id || "all")
                width: groups.width - 14
                height: 38
                size: 13
                latched: modelData.chosen
                text: modelData.label + "   " + modelData.count
                hint: (modelData.chosen ? "Clear " : "Filter by ") + modelData.label
                onClicked: panel.group(modelData)
            }
        }
        ListScroll { view: groups }
        Cap {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 41
            enabled: panel.filtered
            objectName: "clearLibraryFilters"
            text: "Clear filters"
            hint: "Keep the search text and title order."
            onClicked: panel.clearFilters()
        }
    }
    Well {
        x: 187
        y: 55
        width: details.x - x - 14
        height: panel.height - 96
        base: "#11191d"
        enabled: !panel.editing
        GridView {
            id: titles
            objectName: "libraryTitles"
            anchors.fill: parent
            anchors.margins: 7
            // Filtering can replace hundreds of rows with one while Qt is
            // incubating offscreen delegates. Keep only the visible cells
            // and let the image cache handle a return to previous rows.
            cacheBuffer: 0
            model: panel.catalog
            currentIndex: panel.catalog.cursor
            keyNavigationEnabled: false
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            // Column count determines the content height. Reserve the grip
            // independently so filtering cannot feed travel back into layout.
            readonly property real usable: Math.max(1, width - 14)
            readonly property int columns: panel.grid ? Math.max(1, Math.floor(usable / 180)) : 1
            cellWidth: Math.floor(usable / columns)
            cellHeight: panel.grid ? 87 : 58
            delegate: C.AbstractButton {
                id: card
                required property var game
                required property int index
                objectName: "library_" + game.key
                width: titles.cellWidth - 4
                height: titles.cellHeight - 4
                hoverEnabled: true
                readonly property bool chosen: panel.catalog.cursor === index
                Accessible.name: game.title + " · " + game.source
                Help {
                    text: card.game.title + " · " + (card.game.path || card.game.id) + (panel.section ? "" :
                          card.game.id ? "\nDouble-click to use for a profile." : "\nDouble-click to set a window ID.")
                }
                onClicked: panel.catalog.select(index)
                onDoubleClicked: {
                    panel.catalog.select(index);
                    panel.pick();
                }
                background: Rectangle {
                    radius: 5
                    border.color: card.chosen ? "#98c7c3" : "#414a51"
                    color: card.chosen ? "#364f54" : card.hovered ? "#46545e" : "#262e34"
                }
                contentItem: Item {
                    Poster {
                        id: sleeve
                        x: 7
                        anchors.verticalCenter: parent.verticalCenter
                        width: panel.grid ? 46 : 30
                        title: card.game
                        onscreen: card.y < titles.contentY + titles.height && card.y + card.height > titles.contentY
                    }
                    Ink {
                        x: sleeve.x + sleeve.width + 9
                        y: 5
                        width: parent.width - x - 9
                        height: panel.grid ? 45 : 24
                        text: card.game.title
                        wrapMode: Text.Wrap
                        maximumLineCount: panel.grid ? 2 : 1
                        font.pixelSize: 16
                    }
                    Ink {
                        x: sleeve.x + sleeve.width + 9
                        width: parent.width - x - badges.width - 13
                        height: 21
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: panel.grid ? 8 : 4
                        color: "#b9d1d4"
                        font.pixelSize: 13
                        text: card.game.source + (panel.order === 3 && card.game.playedDate ? " · " + card.game.playedDate :
                              panel.order === 2 ? " · " + card.game.addedDate : panel.grid || !card.game.id ? "" : " · " + card.game.id)
                    }
                    Ink {
                        id: badges
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: panel.grid ? 8 : 4
                        height: 21
                        color: "#ffc591"
                        text: card.game.favorite ? "★" : ""
                    }
                }
            }
        }
        ListScroll { id: titleScroll; view: titles }
        Column {
            anchors.centerIn: parent
            spacing: 12
            visible: !panel.catalog.count && !panel.catalog.busy
            Ink {
                width: 300
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                text: search.text || panel.filtered ? "No matches" : panel.section ? "No " + panel.sections[panel.section] + " titles" : "No installed games or applications found"
            }
            Cap {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !!search.text || panel.filtered
                width: 178
                text: "Show all"
                objectName: "showAllTitles"
                hint: "Clear the search and all filters in this section."
                onClicked: { search.clear(); panel.clearFilters(); }
            }
        }
    }
    Item {
        id: details
        readonly property int half: (width - 7) / 2
        x: panel.width - width
        y: 55
        width: Math.max(291, Math.min(363, 291 + 6 * Math.floor((panel.width - 902) / 25)))
        height: panel.height - 96
        visible: !!panel.game.key
        Well {
            width: parent.width
            id: summary
            height: Math.min(220, details.height - 222)
            base: "#112427"
            CatalogImage {
                objectName: "libraryBackdrop"
                anchors.fill: parent
                anchors.margins: 5
                opacity: .21
                collection: panel.catalog.pictures
                entry: panel.game.installed ? panel.game.key : ""
                visible: panel.showing
                backdrop: true
                detail: true
                pixels: width * panel.pixelScale <= 512 ? 512 : width * panel.pixelScale <= 768 ? 768 : 1024
            }
            Poster {
                title: panel.game
                detail: true
                x: 12
                y: 10
                width: 46
            }
            Ink {
                x: 68
                y: 10
                width: parent.width - x - 10
                height: 47
                text: panel.game.title ?? ""
                display: true
                font.pixelSize: 16
                wrapMode: Text.Wrap
                maximumLineCount: 2
                Help { text: panel.game.name ?? "" }
            }
            Ink {
                x: 68
                y: 59
                width: parent.width - x - 10
                height: 23
                font.pixelSize: 14
                text: panel.game.key ? panel.game.source + "  ·  " + (panel.game.id || "No window ID") : ""
                Help { text: parent.text }
            }
            Ink {
                x: 13
                y: 82
                width: parent.width - 26
                height: parent.height - 120
                maximumLineCount: 4
                color: "#c6d5d6"
                font.pixelSize: 14
                elide: panel.manual ? Text.ElideMiddle : Text.ElideRight
                wrapMode: panel.manual ? Text.NoWrap : Text.Wrap
                text: panel.manual ? panel.game.path : panel.game.installed ? [
                          [panel.game.sizeText, panel.game.playedDate ? "Played " + panel.game.playedDate : ""].filter(Boolean).join("   ·   "),
                          summary.height > 194 || !panel.game.playedDate ? "Added " + panel.game.addedDate : "",
                          panel.game.tags?.join(", ")
                      ].filter(Boolean).join("\n") : "No longer installed"
                Help { text: parent.text }
            }
            Ink {
                x: 13
                y: parent.height - 34
                width: parent.width - 26
                height: 24
                color: "#ffc591"
                objectName: "libraryProfile"
                text: panel.manual && !panel.game.installed ? "Program unavailable" : panel.editTarget >= 0 ? "Profile  ·  " + panel.host.titles[panel.editTarget] : "No matching profile"
                Help { text: parent.text }
            }
        }
        Column {
            y: summary.height + 12
            spacing: 8
            visible: !panel.editing
            Cap {
                visible: panel.manual && panel.section === 3
                width: details.width
                objectName: "libraryLocate"
                text: "Locate program…"
                enabled: panel.canEdit && !panel.host.demo
                hint: "Choose the new location. Keep this title’s library settings and window ID."
                onClicked: { program.replace = panel.game.key; program.open(); }
            }
            Row {
                visible: !panel.section
                spacing: 7
                Cap {
                    visible: panel.manual
                    width: panel.game.id ? details.half : details.width
                    height: 51
                    ivory: !panel.game.id && enabled
                    enabled: panel.canEdit
                    objectName: "libraryMatch"
                    text: panel.game.id ? "Window ID…" : "Set window ID…"
                    hint: "Set the ID reported by KWin to use this program with a profile."
                    onClicked: panel.editMatch()
                }
                Cap {
                    visible: !!panel.game.id
                    width: panel.manual ? details.half : details.width
                    height: 51
                    ivory: enabled
                    enabled: panel.canPick
                    objectName: "useInstalled"
                    text: panel.adding ? "Add ID to profile" : panel.editTarget < 0 ? "Create profile" : "Edit profile"
                    hint: "Use the selected title for profile matching. Enter does the same."
                    onClicked: panel.pick()
                }
            }
            Row {
                spacing: 7
                Cap {
                    width: details.half
                    height: 45
                    objectName: "library_favorite"
                    text: "Favorite"
                    latched: !!panel.game.favorite
                    enabled: panel.canEdit
                    hint: latched ? "Remove from Favorites." : "Add to Favorites."
                    onClicked: panel.catalog.change(panel.game.key, "favorite", latched ? "off" : "on")
                }
                Cap {
                    width: details.half
                    height: 45
                    objectName: "libraryRename"
                    text: "Rename"
                    enabled: panel.canEdit
                    hint: "Change the library title. Profiles keep their names."
                    onClicked: {
                        panel.draft = "rename";
                        aliasField.text = panel.game.title;
                        aliasField.forceActiveFocus();
                        aliasField.selectAll();
                    }
                }
            }
            Row {
                spacing: 7
                Cap {
                    width: panel.section === 2 ? details.width : details.half
                    objectName: "libraryVisibility"
                    text: panel.section === 2 ? "Include" : panel.section === 1 ? "Unhide" : "Hide"
                    enabled: panel.canEdit
                    hint: panel.section === 2 ? "Allow this title to appear in scans." :
                          panel.section === 1 ? "Return this title to the library." : "Move to Hidden. Keep profile switching unchanged."
                    onClicked: panel.catalog.change(panel.game.key, panel.section === 2 ? "excluded" : "hidden", (panel.section === 1 || panel.section === 2) ? "off" : "on")
                }
                Cap {
                    width: details.half
                    visible: panel.section !== 2
                    objectName: "libraryRemove"
                    text: "Remove"
                    enabled: panel.canEdit
                    hint: "Remove from this library or exclude from future scans."
                    onClicked: { panel.exclude = false; panel.draft = "remove"; }
                }
            }
        }
        Column {
            y: summary.height + 14
            width: parent.width
            visible: panel.editing
            spacing: 9
            Ink {
                width: parent.width
                height: panel.draft === "match" ? 48 : 65
                wrapMode: Text.WordWrap
                text: panel.draft === "rename" ? "Leave blank to restore the original title. Profile names stay unchanged." :
                      panel.draft === "match" ? "Pick a running window or type its ID. Clear the field to unlink this entry." :
                      panel.manual && !panel.exclude ? "Remove this entry and its settings? Add it manually to bring it back. The program and profiles stay intact." :
                      panel.exclude ? "Keep this title out of future scans. Choose Include under Excluded to bring it back." :
                      "Remove this title and its library settings? The next scan can add it again. The installation and profiles stay intact."
            }
            Cap {
                objectName: "libraryPickWindow"
                visible: panel.draft === "match"
                width: parent.width
                height: 39
                text: "Pick window…"
                enabled: panel.canEdit
                hint: "Click the game window to fill its ID from KWin. You can review it before saving."
                onClicked: panel.catalog.pickWindow(panel.game.key)
            }
            Field {
                id: aliasField
                width: parent.width
                maximumLength: panel.draft === "match" ? 136 : 50
                enabled: !panel.catalog.busy
                onTextEdited: panel.catalog.clearMessage()
                objectName: "libraryTitle"
                visible: panel.draft === "rename" || panel.draft === "match"
                placeholderText: panel.draft === "match" ? "org.example.Game" : panel.game.name ?? ""
                onAccepted: if (submit.enabled) submit.clicked()
                Keys.onEscapePressed: panel.cancel()
            }
            Cap {
                width: parent.width
                visible: panel.draft === "remove"
                objectName: "excludeTitle"
                text: panel.manual ? "Move to Excluded" : "Exclude from future scans"
                latched: panel.exclude
                enabled: !panel.writing
                onClicked: panel.exclude = !panel.exclude
            }
            Row {
                spacing: 7
                Cap {
                    width: 120
                    objectName: "cancelLibraryEdit"
                    text: "Cancel"
                    enabled: !panel.catalog.busy
                    onClicked: panel.cancel()
                }
                Cap {
                    id: submit
                    width: details.width - 127
                    enabled: panel.canEdit
                    orange: panel.draft === "remove"
                    ivory: !orange
                    objectName: "saveLibraryEdit"
                    text: panel.draft === "match" ? "Save ID" : panel.draft === "rename" ? "Save title" : panel.exclude ? "Exclude" : "Remove"
                    onClicked: {
                        if (!enabled) return;
                        if (panel.draft === "remove")
                            panel.catalog.change(panel.game.key, panel.exclude ? "excluded" : "remove", panel.exclude ? "on" : "");
                        else
                            panel.catalog.change(panel.game.key, panel.draft, aliasField.text);
                    }
                }
            }
        }
    }
    Ink {
        anchors.bottom: parent.bottom
        x: 20
        width: parent.width - 40
        height: 32
        color: panel.catalog.failed ? "#ffb380" : "#c1d2d4"
        text: panel.catalog.status || (panel.blocked ? "Finish the open editor task before choosing a profile." :
              panel.section === 2 ? "Include a title to let Crosspoint find it again." :
              panel.section === 1 ? "Hidden titles still match their profiles." :
              panel.section === 3 ? "Rescan after reinstalling a title to restore its library settings." :
              panel.manual && !panel.game.id ? "Set the program’s window ID to match it with a profile." :
              panel.adding ? "Select an installed game or application to add its ID to this profile." :
              "Double-click a title or press Enter to open its profile.")
        Help { text: parent.text }
    }
}
