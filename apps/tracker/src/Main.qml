pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ApplicationWindow {
    id: win
    required property var drawer
    required property bool demo
    required property var account
    minimumWidth: 990; minimumHeight: 650
    // Use Library's opening limits in Qt's logical pixels. Size the cabinet
    // once so moving between screens leaves a manual resize intact.
    Component.onCompleted: {
        const baseWidth = 1320
        const baseHeight = 842
        const scale = Math.min(2, 0.90 * Math.min(Screen.width, Screen.desktopAvailableWidth) / baseWidth,
                               0.81 * Math.min(Screen.height, Screen.desktopAvailableHeight) / baseHeight)
        width = Math.max(minimumWidth, Math.round(baseWidth * scale))
        height = Math.max(minimumHeight, Math.round(baseHeight * scale))
    }
    title: demo ? "Tracker  •  Sample catalogue" : "Tracker"
    visible: true
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    property bool wasMaximized: false
    function toggleMaximized() {
        if (visibility === Window.FullScreen) toggleFullScreen()
        else if (visibility === Window.Maximized) showNormal()
        else showMaximized()
    }
    function toggleFullScreen() {
        if (visibility === Window.FullScreen) {
            // Leaving full screen must precede the maximize request on KWin.
            showNormal()
            if (wasMaximized) showMaximized()
        } else {
            wasMaximized = visibility === Window.Maximized
            showFullScreen()
        }
    }
    Shortcut { sequence: "F11"; onActivated: win.toggleFullScreen() }
    Shortcut { sequences: [StandardKey.Quit]; onActivated: win.close() }
    font.family: "Lato"; font.pixelSize: 15
    palette.dark: "#dbcbac"; palette.mid: "#dbcba9"; palette.light: "#fff6e2"
    palette.highlight: "#306b65"
    palette.highlightedText: "#fffaf0"
    palette.window: "#fbf1d6"; palette.windowText: "#302b20"
    palette.base: "#fff9eb"; palette.text: "#302b20"; palette.button: "#e8dbba"
    palette.buttonText: "#263b36"; palette.placeholderText: "#877d67"

    background: null
    Cabinet {
        id: cabinet
        anchors.fill: parent
        host: win
        headerHeight: header.height
    }
    function compareLists() { comparison.open() }
    function clearSearch() { search.clear() }
    readonly property bool writing: board.editing
    readonly property bool available: !writing && !gitSheet.visible && !comparison.visible && !prefs.visible && !report.visible && !updateDialog.visible
    Binding { target: win.drawer; property: "suspended"; value: !win.available }
    function edit(isNew) {
        if (drawer.busy || writing) return
        debounce.stop()
        board.edit(isNew,tray.kind)
    }
    function activatedFromDesktop(directory) {
        if (!available || drawer.busy) {
            if (directory && directory !== drawer.path) info("Finish the current task before switching catalogues.")
            return
        }
        drawer.openCatalogue(directory)
    }
    onClosing: event => {
        if (gitSheet.locked) {
            event.accepted = false
            info("Wait for the Git operation to finish.")
        } else if (writing) {
            event.accepted = false
            info("Save or cancel your draft before closing.")
        }
    }
    function showReport(heading, text) {
        report.title = heading
        reportText.text = text
        report.open()
    }
    function info(message) {
        toastText.text = message
        toast.open()
        toastTimer.restart()
    }
    function stateName(code) {
        return ({"planned":"Planned","active":"Active","on-hold":"On hold","completed":"Completed","dropped":"Dropped"})[code] || ""
    }
    function tint(kind) {
        return ({"novel":"#3b745d","anime":"#b34a31","movie":"#80517b","series":"#306480","manga":"#966318"})[kind] || "#4b392b"
    }

    Connections {
        target: win.drawer
        function onTmdbRequired(all) { prefs.start(true,all) }
        function onPathChanged() {
            win.account.cancel()
            search.clear()
            debounce.stop()
            tray.clearFilters()
        }
        function onNotice(message) { win.info(message) }
        function onReport(message) { win.showReport("Catalogue report",message) }
        function onLocate(id) { search.clear(); debounce.stop(); tray.clearFilters() }
    }
    Shortcut { enabled: win.available; sequences: [StandardKey.Find]; onActivated: { search.forceActiveFocus(); search.selectAll() } }
    Shortcut { enabled: win.available; sequences: [StandardKey.New]; onActivated: win.edit(true) }
    Shortcut { enabled: win.available && !win.drawer.busy; sequences: [StandardKey.Refresh]; onActivated: win.drawer.reload() }
    Shortcut { enabled: win.available && !win.drawer.busy; sequence: "Ctrl+,"; onActivated: prefs.start(false,false) }
    Shortcut { enabled: win.writing; sequences: [StandardKey.Save]; onActivated: board.save() }
    Shortcut { enabled: win.writing; sequence: "Esc"; onActivated: board.cancel() }

    Item {
        id: header
        objectName: "titleBar"
        width: parent.width; height: 78
        // Only bare header space can start a window gesture. A press
        // in the field belongs to text selection even after leaving it.
        Item {
            anchors.fill: parent
            containmentMask: QtObject {
                function contains(point: point): bool {
                    const hit = controls.childAt(point.x-controls.x,point.y-controls.y)
                    return hit !== search && hit !== createKey && hit !== menuKey && hit !== windowKeys
                }
            }
            TapHandler { onDoubleTapped: win.toggleMaximized() }
            DragHandler {
                objectName: "headerDrag"
                target: null
                onActiveChanged: if (active) win.startSystemMove()
            }
        }
        RowLayout {
            id: controls
            anchors.fill: parent; anchors.leftMargin: cabinet.framed ? 31 : 20; anchors.rightMargin: cabinet.framed ? 31 : 14
            spacing: win.width > 1100 ? 14 : 9
            Image { source: "qrc:/tracker.svg"; sourceSize.width: 46; sourceSize.height: 46 }
            Ink {
                text: "Tracker"; serif: true; font.pixelSize: 37; font.bold: true; color: "#ffebc2"
                style: Text.Raised; styleColor: "#14211e"
            }
            Item { Layout.fillWidth: true }
            TextField {
                id: search; enabled: !win.writing
                objectName: "searchBox"
                Layout.preferredWidth: Math.min(486,win.width*0.35); Layout.preferredHeight: 41
                leftPadding: 44; rightPadding: 42
                color: "#fffae9"; placeholderText: "Search titles, authors, links or IDs"
                placeholderTextColor: "#bac8bb"
                font.pixelSize: 16; selectByMouse: true
                onTextChanged: debounce.restart()
                Timer { id: debounce; interval: 110; onTriggered: if (!win.writing) tray.apply() }
                background: Rectangle {
                    radius: 7; color: "#162e2c"; border.color: search.activeFocus ? "#e6bc77" : "#55736a"
                    Rectangle { x: 1; y: 1; width: parent.width-2; height: 4; color: "#35000000"; radius: 3 }
                }
                Item {
                    x: 16; y: 12; width: 18; height: 18
                    Rectangle { width: 14; height: 14; radius: 7; color: "transparent"; border.width: 2; border.color: "#dcc39a" }
                    Rectangle { x: 11; y: 14; rotation: 45; width: 8; height: 2; radius: 1; color: "#dcc39a" }
                }
                ActionKey {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    text: search.text ? "×" : "⌕"; visible: search.text
                    size: 23; flatInk: true; dark: true; onClicked: search.clear()
                }
            }
            Item { Layout.fillWidth: true }
            ActionKey {
                id: createKey; objectName: "newCardButton"; enabled: !win.drawer.busy && !win.writing
                dark: true; text: "＋  New card"; hint: "New card   Ctrl+N"; size: 16
                Layout.preferredWidth: 132; Layout.preferredHeight: 41
                onClicked: win.edit(true)
            }
            ActionKey {
                id: menuKey; objectName: "menuKey"
                dark: true; hint: "Catalogue menu"
                enabled: !win.writing
                Layout.preferredWidth: 42; Layout.preferredHeight: 41
                contentItem: Item {
                    Column {
                        anchors.centerIn: parent; anchors.verticalCenterOffset: menuKey.down ? 2 : 0
                        spacing: 3
                        Repeater {
                            model: 3
                            Rectangle { width: 16; height: 2; radius: 1; color: "#fffaec" }
                        }
                    }
                }
                onClicked: commands.open()
                PaperMenu {
                    id: commands; objectName: "catalogueMenu"
                    x: menuKey.width-width; y: menuKey.height+6
                    PaperItem { text: "Refresh results…"; enabled: !win.drawer.busy && !win.demo && win.drawer.count > 0; onTriggered: updateDialog.open() }
                    PaperItem { text: "Reload from disk"; shortcutText: "F5"; enabled: !win.drawer.busy; onTriggered: win.drawer.reload() }
                    PaperItem {
                        objectName: "catalogueGit"
                        text: win.demo ? "Catalogue location…" : "Catalogue & Git…"
                        enabled: !win.drawer.busy
                        onTriggered: win.demo ? win.showReport("Catalogue location",win.drawer.path) : gitSheet.start()
                    }
                    PaperItem { text: "Archived cards"; onTriggered: tray.openArchive() }
                    PaperItem { text: "Settings…"; shortcutText: "Ctrl+,"; enabled: !win.drawer.busy; onTriggered: prefs.start(false,false) }
                }
            }
            Rectangle { implicitWidth: 1; implicitHeight: 34; color: "#758a80" }
            WindowKeys {
                id: windowKeys
                host: win
                onToggleMaximized: win.toggleMaximized()
            }
        }
    }

    RowLayout {
        anchors.fill: parent; anchors.margins: cabinet.rim + (win.width > 1100 ? 18 : 8)
        // Include the tab in the input bounds while preserving the sheet width.
        anchors.rightMargin: anchors.leftMargin - board.overhang
        anchors.topMargin: header.height + 19; anchors.bottomMargin: cabinet.base + 20
        spacing: win.width > 1100 ? 30 : 18
        Tray {
            id: tray; enabled: !win.writing
            ui: win; query: search.text
            Layout.fillWidth: true; Layout.fillHeight: true
        }
        IndexCard {
            id: board; objectName: "clipboard"
            ui: win
            Layout.preferredWidth: Math.max(392,win.width*0.362) + board.overhang; Layout.fillHeight: true
        }
    }

    GitSheet { id: gitSheet; drawer: win.drawer }
    Preferences { id: prefs; drawer: win.drawer }
    Compare { id: comparison; ui: win }
    PaperDialog {
        id: report
        width: 708; tabSpace: reportScroll.overhang
        onOpened: reportScroll.home()
        contentItem: ScrollPane {
            id: reportScroll; paperInset: 26; view: reportView
            implicitHeight: Math.min(360, Math.max(48,reportText.contentHeight+8))
            Flickable {
                id: reportView; anchors.fill: parent; clip: true; contentHeight: reportText.contentHeight+8
                boundsBehavior: Flickable.StopAtBounds; flickableDirection: Flickable.VerticalFlick
                TextEdit {
                    id: reportText; width: parent.width; textFormat: TextEdit.PlainText
                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                    color: "#245671"; font.family: "Liberation Mono"; font.pixelSize: 15
                }
            }
        }
    }
    Popup {
        id: toast; parent: Overlay.overlay; x: (win.width-width)/2; y: win.height-height-42
        closePolicy: Popup.NoAutoClose; focus: false
        padding: 15; z: 100
        background: Rectangle { color: "#172f2c"; border.color: "#f5d7a1"; radius: 6 }
        contentItem: Ink { id: toastText; color: "#ffefc7"; font.bold: true }
        Timer { id: toastTimer; interval: 3600; onTriggered: toast.close() }
    }
    PaperDialog {
        id: updateDialog
        width: 510; title: "Refresh matching cards?"
        onAccepted: win.drawer.refreshVisible()
        contentItem: ColumnLayout {
            spacing: 18
            Ink {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: "Check release data for linked titles in these " + win.drawer.count +
                      " results. Tracker sends provider IDs to AniList or TMDB. Completed updates are saved as they arrive."
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ActionKey { text: "Cancel"; flatInk: true; onClicked: updateDialog.reject() }
                ActionKey { text: "Refresh"; dark: true; onClicked: updateDialog.accept() }
            }
        }
    }
}
