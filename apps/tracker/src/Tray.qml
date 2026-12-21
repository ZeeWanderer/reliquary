pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: tray
    required property var ui
    required property string query
    readonly property var drawer: ui.drawer
    property string kind: ""
    property string status: ""
    property string order: "Recent"
    readonly property bool linkedKind: ["anime","manga","novel"].includes(kind)
    function apply() {
        catalogueScroll.stop()
        drawer.filter(query,status,kind,order)
        list.positionViewAtBeginning()
    }
    function clearFilters() { kind = ""; status = ""; order = "Recent"; apply() }
    function openTab(value) {
        kind = value
        status = ""
        apply()
    }
    function openArchive() {
        ui.clearSearch()
        kind = ""
        status = "archive"
        apply()
    }
    function toggleFilter(value) { status = status === value ? "" : value; apply() }
    Component.onCompleted: apply()

    Rectangle {
        x: -2; y: 40; width: parent.width+6; height: parent.height-30
        radius: 13; color: "#65190901"
    }
    Rectangle {
        id: frame
        y: 33; width: parent.width; height: parent.height-y
        radius: 10; border.color: "#112928"; border.width: 2
        gradient: Gradient {
            GradientStop { position: 0; color: "#57716b" }
            GradientStop { position: 0.16; color: "#304d46" }
            GradientStop { position: 0.9; color: "#213e39" }
            GradientStop { position: 0.91; color: "#3e5f57" }
            GradientStop { position: 0.99; color: "#2a4742" }
            GradientStop { position: 1; color: "#152d28" }
        }
        Image { anchors.fill: parent; source: "qrc:/materials/steel.png"; fillMode: Image.Tile }
    }
    Row {
        id: tabs
        readonly property int travel: 6
        x: 12; spacing: 3
        Repeater {
            model: ["","anime","series","movie","novel","manga"]
            delegate: AbstractButton {
                required property string modelData
                required property int index
                id: tab
                readonly property bool picked: tray.kind === modelData
                readonly property real lift: 1 - y / tabs.travel
                readonly property int count: index ? tray.drawer.kindCounts[modelData] || 0 : tray.drawer.total
                Accessible.name: text + ", " + count + " cards"
                Accessible.role: Accessible.PageTab
                Accessible.selected: picked
                y: picked ? 0 : tabs.travel
                Behavior on y { NumberAnimation { duration: 100; easing.type: Easing.OutQuad } }
                width: (tray.width-39)/6
                height: 40
                text: ["All media","Anime","Series","Movies","Novels","Manga"][index]
                onClicked: tray.openTab(modelData)
                background: Rectangle {
                    id: tabPaper
                    topLeftRadius: 7; topRightRadius: 7
                    color: Qt.tint(tab.hovered ? "#ebd7b0" : "#d1bb92", Qt.alpha(strip.color,tab.lift))
                    border.color: Qt.tint("#765438",Qt.alpha(strip.border.color,tab.lift))
                    // Reveal continuous paper through the strip's top rule as the tab rises.
                    Rectangle {
                        parent: joins
                        x: tabs.x + tab.x - strip.x + tabPaper.border.width
                        width: tab.width - 2 * tabPaper.border.width
                        // The border can round up to a whole pixel at fractional scale.
                        height: strip.border.width + 1
                        color: strip.color; opacity: tab.lift
                    }
                    Rectangle {
                        y: 2; x: 5; width: parent.width-10; height: 4
                        color: tab.index ? tray.ui.tint(tab.modelData) : "#306359"; radius: 2
                    }
                    Image { anchors.fill: parent; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
                }
                contentItem: Item {
                    Row {
                        anchors.centerIn: parent; spacing: 5
                        Ink {
                            id: tabLabel
                            text: tab.text; font.bold: true
                            font.pixelSize: tray.width > 610 ? 15 : 13
                            color: tab.picked ? "#193a35" : "#493b2c"
                        }
                        Ink {
                            anchors.verticalCenter: tabLabel.verticalCenter
                            visible: tabLabel.implicitWidth + implicitWidth + 13 <= tab.width
                            text: tab.count; mono: true; font.pixelSize: tray.width > 610 ? 12 : 11
                            color: tab.picked ? "#35584e" : "#645038"
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        id: strip; objectName: "filterStrip"
        y: 38; x: 9; width: parent.width-18; height: 51
        radius: 4; color: "#faecc8"; border.color: "#b59f78"
        Item { id: joins; anchors.fill: parent }
        Image { anchors.fill: parent; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
        RowLayout {
            anchors.fill: parent; anchors.margins: 8; spacing: 2
            Repeater {
                model: ["","active","planned","on-hold","completed","dropped"]
                delegate: AbstractButton {
                    id: stateKey
                    required property string modelData
                    property bool picked: tray.status === modelData
                    text: modelData ? tray.ui.stateName(modelData) : "All"
                    implicitWidth: stateText.implicitWidth+(tray.width > 655 ? 23 : 11); implicitHeight: 31
                    onClicked: { tray.status = modelData; tray.apply() }
                    background: Rectangle { radius: 4; color: stateKey.picked ? "#2c544d" : stateKey.hovered ? "#190b2f28" : "transparent" }
                    contentItem: Ink {
                        id: stateText; font.bold: true; font.pixelSize: tray.width > 610 ? 14 : 12
                        text: stateKey.text; color: stateKey.picked ? "#fcf1d1" : "#504633"; horizontalAlignment: Text.AlignHCenter
                    }
                }
            }
            Item { Layout.fillWidth: true }
            ActionKey {
                flatInk: true; text: tray.order + "  ▾"; hint: "Sort cards"; size: 13
                onClicked: sortMenu.open()
                PaperMenu {
                    id: sortMenu; y: parent.height
                    width: 158
                    Repeater {
                        model: ["Recent","Title","Type"]
                        PaperItem {
                            required property string modelData
                            text: modelData
                            marked: tray.order === modelData
                            onTriggered: { tray.order = modelData; tray.apply() }
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        id: slot
        anchors { top: strip.bottom; left: parent.left; right: parent.right; bottom: foot.top; margins: 10; topMargin: 7; bottomMargin: 0 }
        color: "#172722"; radius: 5; border.color: "#63796d"
        ScrollPane {
            id: catalogueScroll
            objectName: "catalogueScroll"
            anchors.fill: parent; anchors.margins: 4
            view: list
            cabinet: true
            Connections {
                target: tray.drawer
                function onResultsChanged() {
                    catalogueScroll.stop()
                    if (rowMenu.visible) rowMenu.close()
                }
            }
            ListView {
                id: list; anchors.fill: parent
                objectName: "catalogueList"
                pixelAligned: false; flickableDirection: Flickable.VerticalFlick
                clip: true; boundsBehavior: Flickable.StopAtBounds
                // Reuse the visible rows. An asynchronous cache request can
                // outlive its index when a search resets the model mid-scroll.
                reuseItems: true
                cacheBuffer: 0
                model: tray.drawer
                currentIndex: tray.drawer.selected
                keyNavigationEnabled: false
                function context(row, pos) {
                    if (row < 0) return
                    catalogueScroll.stop()
                    tray.drawer.selectRow(row)
                    list.forceActiveFocus()
                    rowMenu.popup(pos)
                }
                Keys.onDownPressed: { catalogueScroll.stop(); tray.drawer.selectRow(currentIndex+1) }
                Keys.onUpPressed: { catalogueScroll.stop(); tray.drawer.selectRow(currentIndex-1) }
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Plus && !tray.drawer.busy && !tray.drawer.current.archived) {
                        tray.drawer.step(currentIndex,false)
                        event.accepted = true
                    } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) {
                        if (currentItem) context(currentIndex,currentItem.mapToItem(list,110,32))
                        event.accepted = true
                    }
                }
                PaperMenu {
                    id: rowMenu; objectName: "rowMenu"; parent: list
                    readonly property var card: tray.drawer.current
                    readonly property var first: (card.sites || [])[0]
                    readonly property bool writable: !card.archived && !tray.drawer.busy
                    PaperItem {
                        text: rowMenu.card.kind === "movie" ? "Mark watched" : "Advance progress"
                        shortcutText: "+"; enabled: rowMenu.writable && !!rowMenu.card.canStep
                        onTriggered: tray.drawer.step(tray.drawer.selected,false)
                    }
                    PaperItem { objectName: "editRow"; text: "Edit card"; enabled: rowMenu.writable; onTriggered: tray.ui.edit(false) }
                    PaperItem { text: "Copy title"; onTriggered: tray.drawer.copy(rowMenu.card.title) }
                    PaperItem {
                        text: rowMenu.first ? "Open " + rowMenu.first.name : "Open link"
                        visible: !!rowMenu.first
                        onTriggered: tray.drawer.openLink(rowMenu.first.url)
                    }
                    PaperItem {
                        text: "Refresh releases"; enabled: rowMenu.writable && !tray.ui.demo
                        visible: rowMenu.card.kind==="series" ? !!rowMenu.card.tmdb : (rowMenu.card.parts || []).length > 0
                        onTriggered: tray.drawer.refresh()
                    }
                    PaperItem {
                        text: rowMenu.card.archived ? "Restore card" : "Archive card"
                        enabled: !tray.drawer.busy
                        onTriggered: tray.drawer.edit({archived:!rowMenu.card.archived},false)
                    }
                }
                delegate: Item {
                    id: row
                    required property var summary
                    required property int index
                    property bool picked: index === tray.drawer.selected
                    property color ink: tray.ui.tint(summary.kind)
                    width: list.width; height: tray.height > 645 ? 76 : 68

                    Rectangle {
                        anchors.fill: parent; anchors.bottomMargin: 2
                        topLeftRadius: 5; topRightRadius: 5
                        gradient: Gradient {
                            GradientStop { position: 0; color: row.picked ? "#fff5cf" : "#fff9e9" }
                            GradientStop { position: 0.07; color: row.picked ? "#ffeab8" : hit.containsMouse ? "#fff9e2" : "#f7efd9" }
                            GradientStop { position: 0.94; color: row.picked ? "#f6d991" : hit.containsMouse ? "#fff2d3" : "#eee4cc" }
                            GradientStop { position: 1; color: "#b7a990" }
                        }
                        Image { anchors.fill: parent; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
                        Rectangle { x: 0; width: row.picked ? 8 : 4; height: parent.height; color: row.ink; topLeftRadius: 4 }
                        Rectangle { x: 81; width: 1; height: parent.height; color: "#66ac573f" }
                        Rectangle { x: 84; width: 1; height: parent.height; color: "#44ac573f" }
                        Rectangle { x: 88; y: parent.height-9; width: parent.width-99; height: 1; color: "#33245666" }
                    }
                    MouseArea {
                        id: hit; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: { catalogueScroll.stop(); tray.drawer.selectRow(row.index); list.forceActiveFocus() }
                        onDoubleClicked: { tray.drawer.selectRow(row.index); if (!row.summary.archived) tray.ui.edit(false) }
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: point => list.context(row.index,row.mapToItem(list,point.position))
                    }
                    Rectangle {
                        x: 14; width: 58; height: 25; radius: 3
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -2
                        color: "transparent"; border.color: row.ink
                        rotation: (row.index % 3 - 1)*1.5
                        Ink {
                            anchors.centerIn: parent; caps: true; font.pixelSize: 10; font.letterSpacing: 0.9
                            text: row.summary.kind; color: row.ink
                        }
                    }
                    Column {
                        x: 99; width: progress.x-x-12; spacing: 4
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -3
                        Ink {
                            width: parent.width; text: row.summary.title; serif: true
                            font.pixelSize: tray.width > 625 ? 21 : 18; font.bold: true
                        }
                        Row {
                            width: parent.width; spacing: 7
                            Rectangle { y: 5; width: 7; height: width; radius: 4
                                color: ({"active":"#377158","on-hold":"#c3862c","planned":"#77746c","completed":"#3c697c","dropped":"#a04536"})[row.summary.status] }
                            Ink {
                                width: parent.width-16; font.pixelSize: 13; color: "#685e4d"
                                text: tray.ui.stateName(row.summary.status)
                                    + (row.summary.author ? "   ·   "+row.summary.author : row.summary.year ? "   ·   "+row.summary.year : "")
                                    + (row.summary.repeat ? "   ·   Repeat "+row.summary.repeat : "")
                                    + (row.summary.review || row.summary.duplicate ? "   ·   Review" : "")
                            }
                        }
                    }
                    Column {
                        id: progress
                        width: Math.min(126,tray.width*0.196); anchors.right: plus.left; anchors.rightMargin: 11
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -2
                        spacing: 3
                        Ink { width: parent.width; horizontalAlignment: Text.AlignRight; text: row.summary.label
                            color: "#254f63"; mono: true; font.pixelSize: tray.width > 605 ? 16 : 14; font.bold: true }
                        Ink { width: parent.width; visible: !!row.summary.available; horizontalAlignment: Text.AlignRight
                            font.pixelSize: 12; font.bold: row.summary.fresh; color: row.summary.fresh ? "#ad4229" : "#726653"
                            text: (row.summary.fresh ? "New  " : "Latest  ") + (row.summary.available || "") }
                    }
                    ActionKey {
                        id: plus; width: 33; height: 32; size: 21
                        anchors.right: parent.right; anchors.rightMargin: 13; anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: -2
                        text: row.summary.kind === "movie" ? "✓" : "+"
                        hint: row.summary.kind === "movie" ? "Mark watched" : "Advance progress"
                        enabled: !!row.summary.canStep && !row.summary.archived && !tray.drawer.busy
                        onClicked: tray.drawer.step(row.index,false)
                    }
                }
            }
        }
        Column {
            anchors.centerIn: parent; spacing: 14; visible: !tray.drawer.count
            Ink { anchors.horizontalCenter: parent.horizontalCenter; font.pixelSize: 25; serif: true; color: "#ffebbc"
                text: tray.drawer.loading ? "Reading catalogue…" :
                      tray.status === "archive" ? "No archived cards" :
                      tray.drawer.total ? "No matching cards" : "Your first card" }
            ActionKey {
                anchors.horizontalCenter: parent.horizontalCenter; text: "Clear filters"; dark: true
                visible: !!tray.query || (!!tray.status && tray.status !== "archive")
                onClicked: { tray.ui.clearSearch(); tray.openTab(tray.kind) }
            }
            ActionKey { anchors.horizontalCenter: parent.horizontalCenter; visible: !tray.drawer.busy; text: "＋  New card"; onClicked: tray.ui.edit(true) }
        }
    }

    Item {
        id: foot; height: 51; anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 18; anchors.rightMargin: 15
            Rectangle {
                Layout.preferredWidth: 146; Layout.preferredHeight: 29; radius: 3
                color: "#e5c382"; border.color: "#19261f"
                Rectangle {
                    anchors.fill: parent; anchors.margins: 4; color: "#f5e7c2"; border.color: "#826138"
                    Ink { anchors.centerIn: parent; mono: true; font.bold: true; font.pixelSize: 13
                        text: tray.drawer.count + (tray.status === "archive" ? " ARCHIVED" : " / " + tray.drawer.total + " CARDS") }
                }
            }
            Item { Layout.fillWidth: true }
            Ink { visible: tray.drawer.busy; text: tray.drawer.activity; color: "#fff4ce"; font.bold: true }
            ActionKey { visible: tray.drawer.busy && !tray.drawer.loading; text: "Stop"; dark: true; onClicked: tray.drawer.stopRefresh() }
            ActionKey {
                visible: !tray.drawer.busy && tray.linkedKind
                text: "Compare AniList…"; size: 13; dark: true; flatInk: true
                enabled: !tray.drawer.busy && !tray.ui.demo
                onClicked: tray.ui.compareLists()
            }
            ActionKey {
                visible: !tray.drawer.busy && tray.linkedKind && (tray.drawer.reviews > 0 || tray.status === "review")
                text: "Review  " + tray.drawer.reviews; size: 13; dark: true; flatInk: tray.status !== "review"
                hint: "Check grouped releases and shared IDs"
                onClicked: tray.toggleFilter("review")
            }
            ActionKey {
                visible: !tray.drawer.busy
                text: tray.status === "archive" ? "Back to catalogue" : "New releases"
                size: 13; dark: true; flatInk: tray.status !== "new" && tray.status !== "archive"
                onClicked: tray.status === "archive" ? tray.openTab("") : tray.toggleFilter("new")
            }
        }
    }
}
