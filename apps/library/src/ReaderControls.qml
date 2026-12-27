pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Shapes

Item {
    id: ui
    objectName: "readerControls"
    required property var reader
    required property var document
    required property ReaderThemes themes
    property bool shown: true
    // Keep this boundary stable when the reader hides its controls.
    readonly property real scrubberTop: scrub.y
    property bool directory: false
    onDirectoryChanged: hints.clear()
    property int tab: 0
    property string panel
    onPanelChanged: {
        hints.clear()
        if (pages && panel !== "search" && findDelay) {
            findDelay.stop()
            // Selecting an early match closes the panel while later pages
            // are still being searched. Keep those results available to F3.
            if (pdfSearch && matchIndex < 0) document.search("")
        }
    }
    property point at
    readonly property int notePage: editing ?
        marks.find(m => m.kind === "note" && m.location === editing)?.page || document.position : document.position
    property string editing
    property bool pages: false
    readonly property bool rtl: pages ? reader.rtl : document.rightToLeft
    readonly property int span: pages ? reader.visiblePages : reader.columns
    readonly property bool night: themes.current.dark
    readonly property color ink: themes.current.accent
    readonly property color rule: themes.current.rule
    readonly property color hover: Qt.rgba(ink.r,ink.g,ink.b,0.14)
    readonly property bool chrome: (shown || directory) && !reader.turning
    readonly property int margin: pages ? 12 : Math.max(21,Math.round(width*(reader.columns === 2 ? 0.04 : 0.089)))
    readonly property int topInset: pages ? Math.round((reader.barHeight-31)/2) : Math.max(8,Math.round(height*0.042-15.5))
    readonly property real toolsLeft: trailing.x
    readonly property bool showSteps: pages && width >= 600 && !directory
    readonly property bool showZoom: pages && width >= 760 && !directory
    readonly property int headSpace: margin + Math.max(leading.width,trailing.width) + 10
    readonly property var entries: document.contents
    readonly property var marks: document.marks
    readonly property var bookmark: marks.find(m => m.kind === "bookmark" &&
             m.page >= reader.first && m.page < reader.first + span)
    // Copy page numbers once per layout. Scrubbing should not allocate a
    // prefix of the entire table of contents for every pointer movement.
    readonly property var starts: entries.map(e => e.page)
    readonly property bool ordered: starts.every((page, i) => !i || page >= starts[i-1])
    function chapterAt(page: int): int {
        // Some books deliberately list headings out of reading order.
        if (!ordered) {
            for (let i = starts.length-1; i >= 0; --i)
                if (starts[i] <= page) return i
            return -1
        }
        let low = 0, high = starts.length
        while (low < high) {
            const mid = (low + high) >> 1
            if (starts[mid] <= page) low = mid + 1
            else high = mid
        }
        return low - 1
    }
    readonly property int currentChapter: chapterAt(document.position)
    readonly property string chapter: entries[currentChapter]?.label ?? reader.bookTitle
    readonly property int chapterEnd: {
        const next = ordered ? starts[currentChapter+1] : starts.find(page => page > document.position)
        return next ? next-1 : reader.total
    }
    function adjust(by: int) {
        if (!document.fixedLayout) reader.textSize = Math.max(13,Math.min(31,reader.textSize+by))
    }
    function context(x: real, y: real) {
        at = Qt.point(x,y)
        panel = "window"
    }
    function toggleControls() {
        if (directory || reader.turning) return
        shown = !shown
    }
    function toggleDirectory() {
        if (reader.turning) return
        panel = ""
        directory = !directory
        if (directory) tab = 0
    }
    property bool pdfSearch: false
    property int matchIndex: -1
    function showMatch(index) {
        const match = matches.model[index]
        if (!match) return
        matchIndex = index
        panel = ""
        directory = false
        reader.showMatch(match)
    }
    function nextMatch(step) {
        if (!matches.count) return find(true)
        if (matchIndex < 0) return showMatch(step > 0 ? 0 : matches.count-1)
        showMatch((matchIndex+step+matches.count)%matches.count)
    }
    function find(textSearch = pages && reader.pdf) {
        if (pages) {
            findDelay.stop()
            if (pdfSearch) document.search("")
            matchIndex = -1
            pdfSearch = !!textSearch
            query.text = pdfSearch ? query.lastSearch : ""
            matches.model = []
            if (pdfSearch && query.text) findDelay.restart()
        }
        shown = true
        panel = "search"
        query.forceActiveFocus()
        query.selectAll()
    }
    function editNote(entry: var) {
        if (pages) shown = true
        editing = entry ? entry.location : ""
        note.text = entry ? entry.label : ""
        panel = "note"
        note.forceActiveFocus()
    }
    function toggleBookmark() {
        if (bookmark) document.mark(bookmark.page,"bookmark","",bookmark.location)
        else document.mark(document.position,"bookmark",chapter,"")
    }
    function jump(page, location) {
        panel = ""
        directory = false
        if (pages) reader.goTo(page,location || "")
        else document.jump(page,location || "")
    }
    ShelfHint {
        id: hints
        objectName: "readerHint"
        night: ui.night
        z: 20
        allowed: ui.reader.active && ui.chrome && !track.pressed &&
                 (!ui.panel || ui.panel === "appearance")
    }
    component Key: Button {
        id: key
        property bool plain: false
        property string hint
        property string shortcutText
        hoverEnabled: true
        onHoveredChanged: {
            if (!hint) return
            if (hovered && (!ui.panel || key === resetType)) hints.offer(key,hint,shortcutText,550)
            else hints.clear(key)
        }
        onPressed: hints.clear(key)
        property bool picked: false
        property int pixels: 13
        focusPolicy: Qt.NoFocus
        height: 31
        width: Math.max(38,implicitContentWidth+21)
        opacity: enabled ? 1 : 0.45
        background: Rectangle {
            visible: !key.plain || key.down || key.hovered
            radius: 5
            border.color: key.plain ? "transparent" : ui.rule
            color: key.down || key.picked ? ui.themes.current.selection
                 : key.hovered ? ui.hover : "transparent"
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: 4
                color: "transparent"
                border.color: key.plain || ui.night ? "transparent" : "#dfffffff"
            }
        }
        contentItem: Text {
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.family: "sans-serif"
            font.bold: true
            font.pixelSize: key.pixels
            color: ui.ink
            text: key.text
            textFormat: Text.PlainText
        }
    }

    Key {
        id: leading
        x: ui.margin
        y: ui.topInset
        visible: ui.chrome
        objectName: "readerContents"
        Accessible.name: ui.directory ? "Resume" : "Contents"
        hint: ui.directory ? "Resume reading" : "Contents, bookmarks and notes"
        shortcutText: "Ctrl+T"
        text: ui.directory ? "Resume" : ""
        width: ui.directory ? 72 : 43
        Column {
            visible: !ui.directory
            anchors.centerIn: parent
            spacing: 3
            Repeater {
                model: 3
                Row {
                    spacing: 3
                    Rectangle { width: 3; height: 3; radius: 1.5; color: ui.ink }
                    Rectangle { width: 11; height: 2; color: ui.ink }
                }
            }
        }
        onClicked: ui.toggleDirectory()
    }
    Key {
        visible: ui.pages && ui.chrome && !ui.directory
        objectName: "toggleThumbnails"
        Accessible.name: "Page thumbnails"
        hint: "Page thumbnails"
        shortcutText: "F7"
        x: leading.x+leading.width+5
        y: ui.topInset
        picked: ui.pages && !!ui.reader.view.strip
        width: 34
        onClicked: ui.reader.changeView({strip: !ui.reader.view.strip})
        Rectangle {
            anchors.centerIn: parent
            color: "transparent"
            width: 18
            height: 15
            border.color: ui.ink
            radius: 2
            Rectangle { x: 6; width: 1; height: parent.height; color: ui.ink }
            Rectangle { x: 2; y: 2; width: 3; height: 4; color: ui.ink }
            Rectangle { x: 2; y: 8; width: 3; height: 4; color: ui.ink }
        }
    }
    Row {
        x: 100
        y: ui.topInset
        visible: ui.pages && ui.chrome && !ui.directory && ui.width >= 710
        spacing: 2
        Key {
            width: 30
            objectName: "jumpBack"
            text: "←"
            hint: "Go back"
            shortcutText: "Alt+Left"
            enabled: ui.pages && ui.reader.past.length > 0
            onClicked: ui.reader.navigate(true)
        }
        Key {
            width: 30
            objectName: "jumpForward"
            text: "→"
            hint: "Go forward"
            shortcutText: "Alt+Right"
            enabled: ui.pages && ui.reader.future.length > 0
            onClicked: ui.reader.navigate(false)
        }
    }
    component PageStep: Key {
        required property bool pointsRight
        readonly property bool forward: pointsRight !== ui.rtl
        visible: ui.showSteps
        objectName: forward ? "nextPages" : "previousPages"
        Accessible.name: hint
        hint: forward ? "Next page" : "Previous page"
        shortcutText: pointsRight ? "Right" : "Left"
        enabled: ui.pages && (forward ? ui.reader.first+ui.span <= ui.reader.total : ui.reader.first > 1)
        width: 32
        text: pointsRight ? "›" : "‹"
        pixels: 21
        onClicked: ui.reader.step(forward ? 1 : -1)
    }
    Row {
        id: trailing
        anchors.right: parent.right
        anchors.rightMargin: ui.pages ? ui.margin + 105 : ui.margin
        y: ui.topInset
        spacing: 5
        visible: ui.chrome
        Key {
            visible: ui.showZoom
            objectName: "documentZoomOut"
            Accessible.name: hint
            hint: "Zoom out"
            shortcutText: "Ctrl+−"
            enabled: ui.pages && ui.reader.view.zoom > 100
            width: 32
            text: "−"
            pixels: 18
            onClicked: ui.reader.zoomBy(-1)
        }
        Key {
            visible: ui.showZoom
            objectName: "documentZoomIn"
            Accessible.name: hint
            hint: "Zoom in"
            shortcutText: "Ctrl++"
            enabled: ui.pages && ui.reader.view.zoom < 400
            width: 32
            text: "+"
            pixels: 18
            onClicked: ui.reader.zoomBy(1)
        }
        Key {
            id: appearanceButton
            visible: !ui.directory
            objectName: "readerAppearance"
            Accessible.name: ui.pages ? "Page layout and zoom" : "Reading appearance"
            hint: ui.pages ? "Page layout and zoom" : ui.document.fixedLayout ? "Theme" : "Text size and theme"
            text: !ui.pages ? "" : ui.showZoom && ui.reader.view.zoom > 100 ? ui.reader.view.zoom+"%" : "View"
            shortcutText: ui.document.fixedLayout && !ui.pages ? "" : "Ctrl + plus or minus"
            plain: true
            width: ui.pages ? 52 : 43
            Row {
                visible: !ui.pages
                anchors.centerIn: parent
                Text { text: "A"; font.family: "serif"; font.pixelSize: 13; color: ui.ink; y: 8 }
                Text { text: "A"; font.family: "serif"; font.pixelSize: 22; color: ui.ink }
            }
            onClicked: ui.panel = "appearance"
        }
        PageStep { pointsRight: false }
        Key {
            id: searchButton
            objectName: "readerSearch"
            visible: !ui.directory
            Accessible.name: hint
            hint: ui.pages && !ui.reader.pdf ? "Go to page" : "Search or go to a page"
            readonly property string label: ui.pages ? ui.document.label(ui.reader.first) : ""
            text: !ui.pages ? "" : ui.width < 550 ? String(ui.reader.first) :
                  label !== String(ui.reader.first) && label.length <= 6 ? label+"  ·  "+ui.reader.first+"/"+ui.reader.total :
                  ui.span === 2 ? ui.reader.first+"–"+(ui.reader.first+1)+" / "+ui.reader.total
                  : ui.reader.first+" / "+ui.reader.total
            width: ui.pages ? Math.max(ui.width < 550 ? 42 : 72,implicitContentWidth+18) : 38
            shortcutText: ui.pages ? "Ctrl+G" : "Ctrl+F"
            plain: true
            Rectangle {
                visible: !ui.pages
                x: 9; y: 6; width: 15; height: 15; radius: 8
                color: "transparent"; border.width: 2; border.color: ui.ink
                Rectangle {
                    x: 12; y: 12; width: 10; height: 2.5; radius: 1; color: ui.ink
                    transformOrigin: Item.Left
                    rotation: 45; antialiasing: true
                }
            }
            onClicked: ui.find()
        }
        PageStep { pointsRight: true }
        Key {
            visible: !ui.directory
            objectName: "readerBookmark"
            plain: true
            Accessible.name: ui.bookmark ? "Remove bookmark" : "Add bookmark"
            hint: ui.bookmark ? "Remove bookmark" : "Add bookmark"
            shortcutText: "Ctrl+D"
            Canvas {
                id: ribbon
                property string stroke: ui.ink
                property bool saved: !!ui.bookmark
                onStrokeChanged: requestPaint()
                onSavedChanged: requestPaint()
                anchors.centerIn: parent
                width: 22; height: 26
                onPaint: {
                    const p = getContext("2d")
                    p.clearRect(0,0,width,height)
                    p.beginPath()
                    p.moveTo(5,4); p.lineTo(17,4); p.lineTo(17,22)
                    p.lineTo(11,18); p.lineTo(5,22); p.closePath()
                    p.fillStyle = saved ? "#b83e2c" : "#2060432d"
                    p.fill()
                    p.lineWidth = 1.6; p.strokeStyle = saved ? "#8a2b1c" : stroke; p.stroke()
                }
            }
            onClicked: ui.toggleBookmark()
        }
        Key {
            id: noteButton
            objectName: "documentNote"
            visible: ui.showSteps
            Accessible.name: hint
            hint: "Add note"
            shortcutText: "Ctrl+N"
            plain: true
            width: 32
            Shape {
                anchors.centerIn: parent
                width: 20
                height: 20
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    fillColor: "transparent"
                    strokeColor: ui.ink
                    strokeWidth: 1.8
                    joinStyle: ShapePath.RoundJoin
                    PathSvg { path: "M2 18 L3 13 L13.5 2.5 Q15 1 16.5 2.5 L17.5 3.5 Q19 5 17.5 6.5 L7 17 Z M11.5 4.5 L15.5 8.5" }
                }
            }
            onClicked: ui.editNote(null)
        }
        Key {
            objectName: "documentSettings"
            visible: ui.pages
            Accessible.name: hint
            hint: "Document settings"
            shortcutText: "Ctrl+,"
            text: "⚙"
            pixels: 19
            width: 34
            plain: true
            onClicked: ui.reader.showSettings()
        }
    }

    Item {
        id: scrub
        objectName: "pageScrubber"
        readonly property bool spread: ui.reader.columns === 2
        readonly property real unit: Math.max(0.8,Math.min(1.35,ui.width / (spread ? 1024 : 768),ui.height / (spread ? 748 : 1004)))
        readonly property real pitch: (spread ? 14 : 15)*unit
        readonly property int half: Math.floor(width/(2*pitch))
        readonly property int preview: track.pressed ? track.page : ui.document.position
        readonly property real fraction: preview <= 1 ? 0 : preview / Math.max(1,ui.reader.total)
        visible: !ui.pages && ui.chrome && !ui.directory && ui.reader.total > 0 && !ui.document.previewing
        enabled: ui.reader.ready
        opacity: enabled ? 1 : 0.2
        width: ui.width*(spread ? 856/1024 : 544/768)
        height: Math.max(28,40*unit)
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - Math.max(49,ui.height*(spread ? 66/748 : 70.5/1004)) - height/2

        // Two mirrored runs. The final dots on each leaf follow the fold,
        // while the thumb and the hit target travel on a straight line.
        Repeater {
            model: ui.pages ? 0 : 2*scrub.half + (scrub.spread ? 0 : 1)
            Rectangle {
                required property int index
                readonly property real slot: index-scrub.half+(scrub.spread ? 0.5 : 0)
                readonly property int rise: !scrub.spread ? 0 : Math.abs(slot)<1 ? 4 : Math.abs(slot)<2 ? 1 : 0
                objectName: "readerDot"+index
                width: Math.max(2,3*scrub.unit)
                height: width
                radius: width/2
                x: (scrub.width-width)/2+slot*scrub.pitch+Math.sign(slot)*Math.sqrt(rise)*scrub.unit
                y: (scrub.height-height)/2-rise*scrub.unit
                color: ui.ink
                opacity: rise === 4 ? 0.55 : rise === 1 ? 0.75 : 1
            }
        }
        Rectangle {
            id: thumb
            readonly property real ratio: track.pressed ? track.fraction :
                                         ui.rtl ? 1-scrub.fraction : scrub.fraction
            x: Math.round(ratio*(parent.width-width))
            anchors.verticalCenter: parent.verticalCenter
            width: Math.round(25*Math.max(0.8,scrub.unit))
            height: Math.round(width*0.84)
            radius: width*0.22
            color: ui.night ? "#59544f" : "#fffef9"
            border.color: ui.night ? "#100f0d" : "#b0a397"
            Rectangle {
                anchors.fill: parent
                anchors.margins: Math.max(2,Math.round(thumb.width*0.12))
                radius: thumb.radius*0.55
                gradient: Gradient {
                    GradientStop { position: 0; color: ui.night ? "#10100e" : "#967858" }
                    GradientStop { position: 0.48; color: ui.night ? "#252422" : "#61412a" }
                    GradientStop { position: 1; color: ui.night ? "#3b3836" : "#795638" }
                }
                Rectangle { anchors.centerIn: parent; width: 3*scrub.unit; height: width; radius: width/2; color: "white" }
            }
        }
        PopoverSurface {
            id: callout
            objectName: "pagePreview"
            night: ui.night
            above: true
            tip: Math.max(29,Math.min(width-29,Math.round(thumb.x+thumb.width/2-x)))
            visible: track.pressed
            readonly property int from: scrub.preview - (scrub.preview-1)%ui.reader.columns
            readonly property int to: Math.min(ui.reader.total,from+ui.reader.columns-1)
            readonly property int chapter: visible ? ui.chapterAt(scrub.preview) : -1
            x: Math.max(0,Math.min(scrub.width-width,thumb.x+(thumb.width-width)/2))
            y: -height-17
            height: 55
            width: Math.min(scrub.width, Math.max(146, Math.min(310,section.implicitWidth+32)))
            Column {
                anchors.centerIn: parent
                spacing: 4
                Text {
                    id: section
                    width: callout.width-20
                    font.family: "serif"
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: ui.night ? "white" : "#643712"
                    text: ui.entries[callout.chapter]?.label ?? ui.reader.bookTitle
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: ui.night ? "#d6d6d6" : "#825a38"
                    text: callout.from === callout.to ? "Page "+callout.from :
                          "Pages "+callout.from+"–"+callout.to
                }
            }
        }
        MouseArea {
            id: track
            anchors.fill: parent
            readonly property real fraction: Math.min(1,Math.max(0,(mouseX-thumb.width/2)/(width-thumb.width)))
            readonly property int page: Math.max(1,Math.round((ui.rtl ? 1-fraction : fraction)*ui.reader.total))
            hoverEnabled: true
            onEntered: if (!ui.panel) hints.offer(track,"Drag to a page","",700)
            onExited: hints.clear(track)
            onReleased: if (page !== ui.document.position) ui.jump(page)
        }
        Text {
            readonly property int pagesLeft: ui.chapterEnd-Math.min(ui.reader.total,ui.reader.first+ui.span-1)
            visible: pagesLeft > 0 && ui.entries.length > 1 && width+40 < scrub.width/2-ui.width*(scrub.spread ? 0.25 : 0)
            anchors.right: parent.right
            y: ui.height-scrub.y-Math.round(5.5*(ui.pages ? 1 : ui.reader.paperScale)+ui.height*0.027)-height
            color: ui.ink
            opacity: 0.68
            font.pixelSize: 11*(ui.pages ? 1 : ui.reader.paperScale)
            text: pagesLeft + (pagesLeft === 1 ? " page" : " pages") + " left in chapter"
        }
    }

    component IndexList: ListView {
        id: indexList
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        delegate: ItemDelegate {
            id: row
            required property int index
            required property var modelData
            readonly property bool current: ui.directory && !ui.panel && (ui.tab === 0 ?
                modelData.page === ui.starts[ui.currentChapter] && modelData.label === ui.chapter : modelData.page === ui.document.position)
            width: indexList.width
            height: Math.max(48,caption.implicitHeight+22)
            focusPolicy: Qt.NoFocus
            background: Rectangle {
                color: row.down || row.hovered ? ui.hover
                     : row.current ? Qt.rgba(ui.ink.r,ui.ink.g,ui.ink.b,0.09) : "transparent"
                Rectangle {
                    height: 1; width: parent.width; anchors.bottom: parent.bottom
                    color: ui.rule; opacity: 0.55
                }
            }
            Text {
                id: caption
                x: 12+Math.min(5,row.modelData.level || 0)*16
                width: parent.width-x-76
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.label
                textFormat: Text.PlainText
                font.family: "serif"
                font.bold: row.current
                font.pixelSize: ui.panel === "search" ? 14 : 17
                color: ui.ink
                maximumLineCount: 3
                wrapMode: Text.WordWrap
                elide: Text.ElideRight
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right
                anchors.rightMargin: 16
                text: row.modelData.page
                font.family: "serif"
                font.pixelSize: 14
                color: ui.ink
                opacity: 0.75
            }
            onClicked: {
                if (modelData.boxes) ui.showMatch(row.index)
                else ui.jump(modelData.page,modelData.location)
            }
            onPressAndHold: { if (modelData.kind === "note") ui.editNote(modelData) }
        }
    }
    Item {
        id: directoryPage
        objectName: "bookDirectory"
        visible: ui.directory
        readonly property int columns: ui.reader.columns
        readonly property real leafWidth: width/columns
        readonly property bool reverse: columns === 2 && ui.rtl
        readonly property var rows: !visible ? [] : ui.tab === 0 ? ui.entries :
            ui.marks.filter(m => m.kind === (ui.tab === 1 ? "bookmark" : "note") &&
                (!filter.visible || (m.label+" "+m.page).toLowerCase().includes(filter.text.toLowerCase()))).sort((a,b) => a.page-b.page)
        TextField {
            id: filter
            objectName: "markFilter"
            visible: ui.pages && ui.tab !== 0
            placeholderText: ui.tab === 1 ? "Filter bookmarks" : "Filter notes"
            color: ui.ink
            placeholderTextColor: ui.night ? "#bbbbbb" : "#86694e"
            background: PopoverFrame { night: ui.night }
            x: tabs.x
            y: 38
            height: 32
            width: tabs.width
            onVisibleChanged: if (!visible) text = ""
        }
        readonly property int split: Math.ceil(rows.length / columns)
        width: parent.width
        y: ui.topInset+48
        height: parent.height-y-33
        Row {
            id: tabs
            x: (directoryPage.reverse ? directoryPage.leafWidth : 0) + ui.margin
            width: directoryPage.leafWidth-2*ui.margin
            Repeater {
                model: ["Contents","Bookmarks","Notes"]
                Key {
                    required property int index
                    required property string modelData
                    width: tabs.width/3
                    text: modelData
                    pixels: Math.min(13,Math.max(9,Math.floor(tabs.width/23)))
                    picked: ui.tab === index
                    onClicked: ui.tab = index
                }
            }
        }
        Text {
            visible: directoryPage.columns === 2
            x: (directoryPage.reverse ? 0 : directoryPage.leafWidth)+ui.margin
            width: tabs.width
            height: tabs.height
            text: ui.reader.bookTitle
            textFormat: Text.PlainText
            color: ui.ink
            font.family: "serif"
            font.pixelSize: 17
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        Repeater {
            model: directoryPage.columns
            IndexList {
                required property int index
                objectName: "directoryLeaf"+index
                x: (directoryPage.reverse ? 1-index : index)*directoryPage.leafWidth+ui.margin
                y: filter.visible ? 76 : 46
                width: tabs.width
                height: directoryPage.height-y
                model: directoryPage.rows.slice(index*directoryPage.split,(index+1)*directoryPage.split)
                onModelChanged: {
                    const here = ui.tab === 0 ? ui.currentChapter-index*directoryPage.split : -1
                    if (here >= 0 && here < model.length) positionViewAtIndex(here,ListView.Center)
                    else positionViewAtBeginning()
                }
            }
        }
        Text {
            x: tabs.x+(tabs.width-width)/2
            anchors.verticalCenter: parent.verticalCenter
            visible: !directoryPage.rows.length
            color: ui.ink
            font.family: "serif"
            text: ui.tab === 0 ? "No contents" : ui.tab === 1 ? "No bookmarks" : "No notes"
        }
    }

    MouseArea {
        anchors.fill: parent
        visible: !!ui.panel
        onPressed: ui.panel = ""
        onWheel: wheel => wheel.accepted = true
    }
    ActionPopover {
        id: windowMenu
        objectName: "readerWindowMenu"
        parent: ui
        visible: ui.panel === "window"
        onClosed: if (ui.panel === "window") ui.panel = ""
        night: ui.night
        width: Math.min(ui.width-24,268)
        pointer: ui.at.x
        // A short window can fit the menu but have no room on either
        // side of the click. Use the shelf's plain frame in that case.
        readonly property bool fitsBelow: ui.at.y+height+31 <= ui.height
        above: !fitsBelow && ui.at.y >= height+29
        showTip: fitsBelow || above
        y: Math.round(!showTip ? (ui.height-height)/2
                     : above ? ui.at.y-height-19 : ui.at.y+19)
        choices: [
            { name: "readerToggleControls", label: ui.shown ? "Hide controls" : "Show controls",
              hidden: ui.directory },
            { name: "documentAddNote", label: "Add note", hint: "Ctrl+N", hidden: !ui.pages || ui.directory || !ui.reader.ready },
            { name: "documentPreferences", label: "Document settings", hint: "Ctrl+,", hidden: !ui.pages },
            { name: "readerFullscreen", label: ui.reader.fullscreen ? "Exit full screen" : "Full screen",
              hint: "F11", group: !ui.directory },
            { name: "readerMaximize", label: ui.reader.full ? "Restore" : "Maximize",
              hidden: ui.reader.fullscreen && !ui.reader.restoreMaximized },
            { name: "readerResetWindow", label: "Reset window size",
              hidden: ui.reader.visibility !== Window.Windowed },
            { name: "readerMinimize", label: "Minimize" },
            { name: "readerClose", label: ui.pages ? "Close document" : "Close book", hint: "Ctrl+W", group: true }
        ].filter(choice => !choice.hidden)
        onTriggered: index => {
            switch (choices[index].name) {
            case "readerToggleControls": ui.toggleControls(); break
            case "documentAddNote": ui.editNote(null); break
            case "documentPreferences": ui.reader.showSettings(); break
            case "readerFullscreen": ui.reader.toggleFullscreen(); break
            case "readerMaximize": ui.reader.toggleMaximized(); break
            case "readerResetWindow": ui.reader.resetWindowSize(); break
            case "readerMinimize": ui.reader.minimize(); break
            case "readerClose": ui.reader.close(); break
            }
        }
    }

    component PanelButton: PopoverButton {
        night: ui.night
        height: 35
        font.pixelSize: 14
    }

    PopoverSurface {
        id: pop
        objectName: "readerPopover"
        visible: !!ui.panel && ui.panel !== "window"
        night: ui.night
        readonly property Item button: ui.panel === "search" ? searchButton
            : ui.panel === "note" && noteButton.visible ? noteButton : appearanceButton
        readonly property real pointer: trailing.x+button.x+button.width/2
        width: Math.min(ui.width-28,ui.panel === "appearance" ? 300 : 370)
        height: body.implicitHeight+32
        x: Math.round(Math.max(14,Math.min(ui.width-width-14,
            (ui.directory ? ui.width/2 : pointer)-width/2)))
        y: Math.round(ui.directory ? (ui.height-height)/2 : trailing.y+trailing.height+17)
        tip: ui.directory ? -1 : Math.round(Math.max(29,Math.min(width-29,pointer-x)))
        MouseArea { anchors.fill: parent }
        Column {
            id: body
            anchors.centerIn: parent
            width: parent.width-28
            spacing: 8
            readonly property real cellWidth: (width-2*themeGrid.spacing)/themeGrid.columns
            Row {
                visible: ui.panel === "appearance" && !ui.document.fixedLayout && !ui.pages
                spacing: themeGrid.spacing
                PanelButton {
                    objectName: "readerSmaller"
                    Accessible.name: "Smaller text"
                    enabled: ui.reader.textSize > 13
                    text: "A"
                    font { family: "serif"; bold: false; pixelSize: 15 }
                    width: body.cellWidth
                    onClicked: ui.adjust(-1)
                }
                Key {
                    id: resetType
                    objectName: "readerResetText"
                    readonly property int defaultSize: ui.pages ? 0 : ui.reader.initialFont()
                    readonly property bool atDefault: !ui.pages && ui.reader.textSize === defaultSize
                    plain: true
                    width: body.cellWidth
                    height: 35
                    opacity: 1
                    padding: 0
                    text: ui.reader.textSize+" pt"
                    Accessible.name: "Text size "+text+(atDefault ? ", default" : "")
                    hint: "Reset to "+defaultSize+" pt"
                    shortcutText: "Ctrl+0"
                    Accessible.description: hint+" ("+shortcutText+")"
                    enabled: !ui.reader.automaticTextSize || !atDefault
                    contentItem: Item {
                        Column {
                            anchors.centerIn: parent
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: resetType.text
                                color: ui.ink
                                font { pixelSize: 14; bold: true }
                            }
                            Text {
                                objectName: "readerDefaultSize"
                                anchors.horizontalCenter: parent.horizontalCenter
                                visible: resetType.atDefault
                                text: "Default"
                                color: ui.ink
                                font.pixelSize: 11
                            }
                        }
                    }
                    onClicked: ui.reader.resetTextSize()
                }
                PanelButton {
                    objectName: "readerLarger"
                    Accessible.name: "Larger text"
                    enabled: ui.reader.textSize < 31
                    text: "A"
                    font { family: "serif"; bold: false; pixelSize: 22 }
                    width: body.cellWidth
                    onClicked: ui.adjust(1)
                }
            }
            Loader {
                active: ui.pages && ui.panel === "appearance"
                visible: active
                width: body.width
                sourceComponent: DocumentOptions { reader: ui.reader }
            }
            Grid {
                id: themeGrid
                visible: ui.panel === "appearance" && !ui.pages
                columns: 3
                spacing: 4
                Repeater {
                    model: ui.pages ? [] : ui.themes.choices
                    ReaderSwatch {
                        width: body.cellWidth
                        sample: modelData.paper
                        highlighted: ui.themes.current === modelData
                        onClicked: ui.reader.theme = modelData.key
                    }
                }
            }
            PanelButton {
                visible: ui.panel === "appearance" && (!ui.pages || !ui.showSteps)
                objectName: "readerAddNote"
                width: body.width
                text: "Add note"
                onClicked: ui.editNote(null)
            }
            Row {
                visible: ui.panel === "search" && ui.pages && ui.reader.pdf
                spacing: 4
                DocumentChoice {
                    scheme: ui.themes.current
                    text: "Find text"
                    width: (body.width-4)/2
                    picked: ui.pdfSearch
                    onClicked: ui.find(true)
                }
                DocumentChoice {
                    scheme: ui.themes.current
                    text: "Go to page"
                    width: (body.width-4)/2
                    picked: !ui.pdfSearch
                    onClicked: ui.find(false)
                }
            }
            TextField {
                id: query
                property string lastSearch
                visible: ui.panel === "search"
                width: body.width
                color: ui.ink
                objectName: "readerQuery"
                placeholderText: ui.pdfSearch ? "Find in PDF" : ui.pages ? "Page 1–" + ui.reader.total : "Search text or go to a page"
                height: 34
                leftPadding: 10
                font.pixelSize: 15
                placeholderTextColor: ui.night ? "#bfbfbf" : "#86694e"
                background: PopoverFrame { night: ui.night }
                readonly property int target: ui.pages ? ui.document.pageNumber(text) : 0
                onAccepted: {
                    if (ui.pdfSearch) {
                        if (matches.count) ui.showMatch(0)
                    } else if (ui.pages) {
                        if (target) ui.jump(target)
                    } else if (matches.count) ui.jump(matches.model[0].page,matches.model[0].location)
                }
                onTextChanged: if (!ui.pages || ui.pdfSearch) {
                    if (ui.pdfSearch) lastSearch = text
                    ui.matchIndex = -1
                    matches.model = []
                    findDelay.restart()
                }
                Timer { id: findDelay; interval: 160; onTriggered: ui.document.search(query.text) }
            }
            PanelButton {
                visible: ui.panel === "search" && ui.pages && !ui.pdfSearch
                width: body.width
                enabled: query.target > 0
                text: "Go to page"
                onClicked: ui.jump(query.target)
            }
            Text {
                visible: ui.panel === "search" && ui.pdfSearch && !!query.text
                text: ui.pdfSearch ? ui.document.searchStatus : ""
                color: ui.ink
                font.pixelSize: 13
            }
            PopoverFrame {
                visible: ui.panel === "search" && (!ui.pages || ui.pdfSearch)
                night: ui.night
                width: body.width
                height: Math.min(ui.height*0.46,310)
                IndexList {
                    id: matches
                    anchors.fill: parent
                    anchors.margins: 2
                    Connections {
                        target: ui.document
                        function onIndexChanged() { if (matches.visible) findDelay.restart() }
                        function onFound(results) {
                            if (findDelay.running) return
                            if ((ui.panel === "search" && matches.visible) || (ui.pdfSearch && ui.matchIndex >= 0))
                                matches.model = results
                        }
                    }
                }
            }
            Text {
                visible: ui.panel === "note"
                text: "Page "+ui.notePage
                color: ui.ink
            }
            ScrollView {
                visible: ui.panel === "note"
                width: body.width
                height: 155
                TextArea {
                    id: note
                    objectName: "readerNoteText"
                    color: ui.ink
                    font.family: "serif"
                    wrapMode: TextEdit.Wrap
                    padding: 9
                    background: PopoverFrame { night: ui.night }
                }
            }
            PanelButton {
                visible: ui.panel === "note"
                objectName: "readerSaveNote"
                enabled: ui.reader.ready
                width: body.width
                text: note.text.trim() ? "Save note" : ui.editing ? "Delete note" : "Cancel"
                onClicked: {
                    if (note.text.trim() || ui.editing) ui.document.mark(ui.notePage,"note",note.text.trim(),ui.editing)
                    ui.panel = ""
                }
            }
        }
    }
}
