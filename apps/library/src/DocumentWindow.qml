pragma ComponentBehavior: Bound
import QtQuick
import QtCore as Core
import Library.Reader
import Reliquary.Desktop

Window {
    id: viewer
    objectName: "documentReader"
    property string fileId
    property string libraryRoot
    property string libraryId
    required property string path
    property string bookTitle: path.split("/").pop().replace(/\.[^.]*$/, "")
    property string author
    readonly property bool managed: !!libraryRoot
    signal read()
    title: bookTitle
    flags: Qt.Window | Qt.FramelessWindowHint
    Core.Settings {
        id: bookSettings
        category: "reader"
        property int theme: 0
    }
    Core.Settings {
        id: preferences
        category: "document"
        property int theme: -1
        property int previewSize: 1
    }
    property alias theme: preferences.theme
    property alias previewSize: preferences.previewSize
    ReaderThemes { id: palettes; selected: viewer.theme < 0 ? bookSettings.theme : viewer.theme }
    readonly property var scheme: palettes.current
    color: "transparent"
    property Window settingsWindow
    Component {
        id: settingsComponent
        DocumentSettings { reader: viewer; themes: palettes }
    }
    function showSettings() {
        controls.panel = ""
        if (!settingsWindow) settingsWindow = settingsComponent.createObject(viewer)
        settingsWindow.show()
        settingsWindow.requestActivate()
    }
    onClosing: {
        canvas.remember()
        if (settingsWindow) settingsWindow.close()
    }
    readonly property bool pdf: path.toLowerCase().endsWith(".pdf")
    property alias document: book
    property bool overview: false
    property bool selecting: false
    property bool lens: false
    property int highlightPage: 0
    property var highlights: []
    property var past: []
    property var future: []
    function pushJump(point) {
        if (!point) return
        past = past.slice(-79).concat([point])
        future = []
    }
    function navigate(back: bool) {
        const history = back ? past : future
        if (!history.length || !ready) return
        const point = history[history.length-1]
        const here = canvas.capture()
        const opposite = back ? future : past
        if (back) {
            past = past.slice(0,-1)
            if (here) future = opposite.concat([here])
        } else {
            future = future.slice(0,-1)
            if (here) past = opposite.concat([here])
        }
        goTo(point.page,"",false,point)
    }
    function showMatch(match) {
        const r = match.boxes[0]
        goTo(match.page,"",true,{page:match.page,leaf:match.page,x:r.x+r.width/2,y:r.y+r.height/2,u:0.5,v:0.5})
        highlightPage = match.page
        highlights = match.boxes
    }
    function notify(message) {
        notice.text = message
        dismiss.restart()
    }
    function toggleTool(name) {
        const enable = !viewer[name]
        lens = selecting = false
        viewer[name] = enable
        controls.panel = ""
        if (enable) notify(lens ? "Move to magnify · Esc to finish" : "Drag over text · Esc to finish")
    }
    function toggleOverview() {
        if (!ready) return
        controls.panel = ""
        controls.directory = false
        if (!overview) canvas.remember()
        controls.shown = true
        overview = !overview
        if (!overview) Qt.callLater(stripPanel.refit)
    }
    minimumWidth: 452
    minimumHeight: 452
    readonly property size openingSize: Qt.size(Math.min(1240,Screen.desktopAvailableWidth*0.88),
                                                Math.min(960,Screen.desktopAvailableHeight*0.88))
    readonly property bool full: !placement.framed
    readonly property bool fullscreen: placement.fullscreen
    readonly property bool restoreMaximized: placement.maximized
    readonly property bool turning: false
    readonly property var view: book.pageView
    readonly property int total: book.count
    readonly property string failure: book.error
    readonly property bool ready: book.available && !failure && !book.resumeWarning
    readonly property bool canTurn: ready && !overview && active && !controls.directory && !controls.panel
    readonly property bool canZoom: !overview && total > 0 && !failure && !book.resumeWarning && active &&
                                    !controls.directory && (!controls.panel || controls.panel === "appearance")
    readonly property bool rtl: !!view.rtl
    readonly property bool continuous: !!view.continuous
    readonly property bool magnified: !!view.fitWidth || view.zoom > 100
    readonly property int columns: view.columns || (canvas.width > canvas.height*1.08 ? 2 : 1)
    readonly property int first: book.firstOf(canvas.displayedPage,book.grouping)
    readonly property int visiblePages: first === total ? 1 : book.spanAt(first,book.grouping)
    readonly property bool strip: !!view.strip && controls.chrome && !controls.directory
    readonly property int barHeight: casing.rail

    WindowPlacement { id: placement }
    function toggleFullscreen() { placement.toggleFullscreen() }
    function toggleMaximized() { if (fullscreen) showNormal(); else placement.toggleMaximized() }
    function minimize() { placement.minimize() }
    function resetWindowSize() {
        if (visibility !== Window.Windowed) return
        width = openingSize.width
        height = openingSize.height
    }
    function changeView(options) {
        if (!canZoom) return
        book.setPageView(options)
    }
    function zoomBy(step: int) {
        changeView({zoom: Math.max(100,Math.min(400,view.zoom + step*25))})
    }
    function goTo(page, location = "", record = true, point = null) {
        if (page < 1 || page > total || book.resumeWarning || failure) return
        if (record) pushJump(canvas.capture() || canvas.anchor)
        if (overview) toggleOverview()
        highlightPage = 0
        book.selectText(0,Qt.point(0,0),Qt.point(0,0))
        canvas.stop()
        book.jump(page,location)
        canvas.reveal(page,point)
    }
    function step(amount: int) {
        if (!canTurn) return
        goTo(amount > 0 ? first+visiblePages : book.firstOf(first-1,book.grouping),"",false)
    }
    onActiveChanged: if (!active) controls.panel = ""
    ReaderDocument {
        id: book
        objectName: "readerDocument"
        grouping: viewer.columns === 1 ? ReaderDocument.Single :
                  viewer.view.cover ? ReaderDocument.CoverFirst : ReaderDocument.Paired
        onSelectedText: (page,regions,message) => {
            viewer.highlightPage = page
            viewer.highlights = regions
            viewer.notify(message)
        }
        onOpened: {
            canvas.reveal(position,savedPoint())
            viewer.read()
        }
    }
    Component.onCompleted: {
        placement.open(viewer,"document",openingSize)
        book.open(path,fileId,libraryRoot,libraryId)
    }
    ReaderPicker { id: picker; onAccepted: book.choose(selectedFile) }
    // The transient settings window also keeps its parent active.
    component ViewerShortcut: Shortcut {
        property bool available: true
        enabled: available && viewer.contentItem.activeFocus && !canvas.tracking
    }
    ViewerShortcut { sequence: "Ctrl+O"; available: !viewer.managed; onActivated: picker.open() }
    ViewerShortcut { sequence: "Ctrl+,"; onActivated: viewer.showSettings() }
    ViewerShortcut { sequence: "Ctrl+W"; onActivated: viewer.close() }
    ViewerShortcut { sequence: "F11"; onActivated: viewer.toggleFullscreen() }
    ViewerShortcut { sequence: "F7"; available: viewer.canZoom; onActivated: viewer.changeView({strip: !viewer.view.strip}) }
    ViewerShortcut { sequence: "Ctrl+G"; available: viewer.ready && !viewer.overview; onActivated: controls.find(false) }
    ViewerShortcut { sequence: "Ctrl+F"; available: viewer.ready && !viewer.overview; onActivated: controls.find(viewer.pdf) }
    ViewerShortcut { sequence: "F3"; available: viewer.canTurn && viewer.pdf; onActivated: controls.nextMatch(1) }
    ViewerShortcut { sequence: "Shift+F3"; available: viewer.canTurn && viewer.pdf; onActivated: controls.nextMatch(-1) }
    ViewerShortcut { sequence: "Ctrl+C"; available: viewer.canTurn; onActivated: book.copySelection() }
    ViewerShortcut { sequence: "Ctrl+Shift+O"; available: viewer.ready; onActivated: viewer.toggleOverview() }
    ViewerShortcut { sequences: ["Alt+Left","Alt+Shift+Left"]; available: viewer.canTurn; onActivated: viewer.navigate(true) }
    ViewerShortcut { sequences: ["Alt+Right","Alt+Shift+Right"]; available: viewer.canTurn; onActivated: viewer.navigate(false) }
    ViewerShortcut { sequence: "Ctrl+N"; available: viewer.canTurn; onActivated: controls.editNote(null) }
    ViewerShortcut { sequence: "Ctrl+T"; available: viewer.ready && !viewer.overview; onActivated: controls.toggleDirectory() }
    ViewerShortcut { sequences: ["Ctrl+B","Ctrl+D"]; available: viewer.canTurn; onActivated: controls.toggleBookmark() }
    ViewerShortcut { sequences: ["Ctrl++","Ctrl+="]; available: viewer.canZoom; onActivated: viewer.zoomBy(1) }
    ViewerShortcut { sequence: "Ctrl+-"; available: viewer.canZoom; onActivated: viewer.zoomBy(-1) }
    ViewerShortcut { sequence: "Ctrl+0"; available: viewer.canZoom; onActivated: viewer.changeView({zoom: 100,fitWidth: false}) }
    ViewerShortcut { sequence: "Right"; available: viewer.canTurn; onActivated: viewer.step(viewer.rtl ? -1 : 1) }
    ViewerShortcut { sequence: "Left"; available: viewer.canTurn; onActivated: viewer.step(viewer.rtl ? 1 : -1) }
    ViewerShortcut { sequences: ["PgDown","Space"]; available: viewer.canTurn; onActivated: canvas.screenStep(1) }
    ViewerShortcut { sequences: ["PgUp","Backspace"]; available: viewer.canTurn; onActivated: canvas.screenStep(-1) }
    ViewerShortcut { sequences: ["Home","Ctrl+Home"]; available: viewer.canTurn; onActivated: viewer.goTo(1) }
    ViewerShortcut { sequences: ["End","Ctrl+End"]; available: viewer.canTurn; onActivated: viewer.goTo(viewer.total) }
    Shortcut {
        sequence: "Escape"
        enabled: viewer.contentItem.activeFocus
        onActivated: {
            if (viewer.overview) viewer.toggleOverview()
            else if (canvas.tracking) canvas.dropViewport(true)
            else if (controls.panel) controls.panel = ""
            else if (controls.directory) controls.toggleDirectory()
            else if (viewer.lens || viewer.selecting || viewer.highlightPage) {
                viewer.lens = viewer.selecting = false
                viewer.highlightPage = 0
                book.selectText(0,Qt.point(0,0),Qt.point(0,0))
            }
            else if (!controls.shown) controls.shown = true
            else if (viewer.fullscreen) viewer.toggleFullscreen()
            else viewer.close()
        }
    }

    DocumentFrame {
        id: casing
        scheme: viewer.scheme
        field: controls.directory ? viewer.scheme.stock : viewer.scheme.surround
        framed: placement.framed
        showBar: controls.chrome
    }
    Item {
        width: parent.width
        height: casing.rail
        visible: controls.chrome
        DragHandler {
            target: null
            onActiveChanged: if (active) viewer.startSystemMove()
        }
        TapHandler { onDoubleTapped: viewer.toggleMaximized() }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            x: viewer.overview ? 145 : viewer.width >= 710 ? 170 : 107
            width: Math.max(0,(viewer.overview ? viewer.width-120 : controls.toolsLeft)-x-12)
            text: viewer.bookTitle
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font { bold: true; pixelSize: 14 }
            color: viewer.scheme.accent
        }
        PopoverButton {
            objectName: "resumeFromOverview"
            visible: viewer.overview
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            text: "Back to page"
            height: 30
            width: 120
            font.pixelSize: 14
            night: viewer.scheme.dark
            onClicked: viewer.toggleOverview()
        }
        Row {
            anchors { right: parent.right; rightMargin: 9; verticalCenter: parent.verticalCenter }
            spacing: 3
            Repeater {
                model: ["Minimize",viewer.full ? "Restore" : "Maximize","Close"]
                PopoverButton {
                    required property int index
                    required property string modelData
                    width: 30
                    height: 28
                    night: viewer.scheme.dark
                    Accessible.name: modelData
                    text: index === 0 ? "−" : index === 1 ? (viewer.full ? "❐" : "□") : "×"
                    onClicked: {
                        if (index === 0) viewer.minimize()
                        else if (index === 1) viewer.toggleMaximized()
                        else viewer.close()
                    }
                }
            }
        }
    }
    DocumentCanvas {
        id: canvas
        objectName: "documentCanvas"
        reader: viewer
        book: book
        x: casing.inset+stripPanel.width
        y: casing.rail
        width: parent.width-x-casing.inset
        height: parent.height-y-casing.foot
        visible: !controls.directory && !viewer.failure && !viewer.overview
        enabled: !controls.panel && !book.resumeWarning
        onToggleControls: controls.toggleControls()
    }
    DocumentStrip {
        id: stripPanel
        objectName: "documentStrip"
        visible: viewer.strip && !viewer.overview
        width: visible ? Math.round(Math.min(viewer.width/3,
            Math.min(156,Math.max(104,viewer.width*0.14)) * (0.75+viewer.previewSize*0.25))) : 0
        x: casing.inset
        y: casing.rail
        height: canvas.height
        book: book
        canvas: canvas
    }
    Text {
        visible: !!viewer.failure || !viewer.total
        anchors.centerIn: parent
        width: parent.width*0.72
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: viewer.failure || "Opening document…"
        textFormat: Text.PlainText
        font.pixelSize: 16
        color: viewer.scheme.accent
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        enabled: !viewer.overview
        onPressed: event => controls.context(event.x,event.y)
    }
    ReaderControls {
        id: controls
        visible: !viewer.overview
        z: 2
        anchors.fill: parent
        pages: true
        reader: viewer
        document: book
        themes: palettes
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.BackButton | Qt.ForwardButton
        enabled: viewer.canTurn
        onPressed: event => viewer.navigate(event.button === Qt.BackButton)
    }
    Loader {
        z: 3
        active: viewer.overview
        y: canvas.y
        height: canvas.height
        x: casing.inset
        width: viewer.width-2*casing.inset
        sourceComponent: DocumentOverview { reader: viewer; book: book }
    }
    Rectangle {
        visible: dismiss.running
        z: 4
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 46 }
        radius: 6
        width: notice.implicitWidth+28
        height: 36
        color: viewer.scheme.stock
        border.color: viewer.scheme.rule
        Text { id: notice; anchors.centerIn: parent; color: viewer.scheme.accent; textFormat: Text.PlainText }
        Timer { id: dismiss; interval: 2500 }
    }
    ReaderRecovery { reader: viewer; book: book; controls: controls }
    WindowEdges {
        objectName: "documentEdges"
        window: viewer
        anchors.fill: parent
        visible: casing.framed
        toolbarPadding: 6
        toolbarHeight: casing.rail
        grip: 8
    }
}
