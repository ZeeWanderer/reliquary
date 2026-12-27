pragma ComponentBehavior: Bound
import QtQuick
import Library.Reader
import Reliquary.Desktop

Item {
    id: canvas
    required property var reader
    required property ReaderDocument book
    signal toggleControls()
    readonly property bool scrolling: reader.continuous
    readonly property int mode: book.grouping
    readonly property real zoom: (reader.view.zoom || 100)/100
    readonly property real pageWidth: Math.max(1,width-24)
    readonly property real gap: scrolling ? reader.view.gap ?? 12 : 0
    readonly property real pageHeight: Math.max(1,height-(scrolling ? gap : 16))
    readonly property int rows: rowOf(book.count)+1
    property real panX: 0.5
    property int focusPage: 0
    property bool positioning: true
    property bool tracking: false
    property real trackCenter: 0
    // Keep the preview on screen until the renderer accepts the drop.
    property int droppedPage: 0
    // The viewport can cross many pages before a wheel coast or rail drag
    // settles. Its page drives the controls independently of saved progress.
    readonly property int displayedPage: tracking || (scrolling && focusPage > 0)
                                         ? focusPage : droppedPage || book.position
    property int wheelAngle: 0
    // Row indices belong to the current layout. Page numbers belong to
    // the file and are the only values used by notes and reading progress.
    function rowOf(page: int): int {
        if (page <= 0) return -1
        if (mode === ReaderDocument.Single) return page-1
        return Math.floor((page - (mode === ReaderDocument.CoverFirst ? 0 : 1))/2)
    }
    function startOf(row: int): int {
        if (mode === ReaderDocument.Single) return row+1
        return mode === ReaderDocument.CoverFirst ? Math.max(1,row*2) : row*2+1
    }
    function stop() {
        settle.stop()
        surface.stop()
    }
    // Store anchors in source-page coordinates. Screen fractions let us
    // keep the same point under the cursor during zoom and restore a
    // settled viewport at a different window size.
    property var anchor: null
    property var beforeDrag: null
    function requestVisible() {
        if (!book) return
        if (!visible || !scrolling || !book.count || !height || !width) {
            book.visibleRange(0,0)
            return
        }
        const first = list.indexAt(width/2,list.contentY+0.5)
        const last = list.indexAt(width/2,list.contentY+height-0.5)
        if (first < 0) return
        const start = startOf(first)
        book.visibleRange(start,last >= first ? Math.min(book.count,startOf(last+1)-1)
                                              : Math.min(book.count,start+9))
    }
    onVisibleChanged: Qt.callLater(requestVisible)
    function capture(x = width/2, y = height/2) {
        const page = focusPage || book.position
        const hit = hitTest(x,y)
        const leaf = hit && rowOf(hit.page) === rowOf(page) ? hit : leafFor(page)
        if (!leaf || !leaf.loaded || !width || !height) return null
        const p = leaf.mapFromItem(canvas,x,y)
        const source = leaf.source(p.x,p.y)
        return {page: page, leaf: leaf.page, x: source.x, y: source.y, u: x/width, v: y/height}
    }
    function remember() {
        if (positioning || tracking || !visible || !book.available) return
        anchor = capture()
        if (anchor) book.rememberPoint(anchor)
    }
    function hitTest(x: real, y: real): Item {
        const index = list.indexAt(width/2,list.contentY+y-list.y)
        const row = list.itemAtIndex(index)
        if (!row) return null
        for (let i=0; i<row.span; ++i) {
            const leaf = row.tile(i)
            if (!leaf) continue
            const at = leaf.mapFromItem(canvas,x,y)
            if (leaf.contains(at)) return leaf
        }
        return null
    }
    function reveal(page: int, point = null) {
        stop()
        tracking = false
        droppedPage = 0
        positioning = true
        selected = 0
        focusPage = page
        panX = 0.5
        anchor = point && point.page === page ? point : null
        Qt.callLater(position)
    }
    function position() {
        if (!book.count || !positioning || !focusPage || !width || !height) return
        list.forceLayout()
        const index = scrolling ? rowOf(focusPage) : 0
        list.positionViewAtIndex(index,ListView.Beginning)
        const row = list.itemAtIndex(index)
        if (!row) return
        if (anchor && anchor.page === focusPage) {
            const leaf = leafFor(anchor.leaf)
            if (leaf && leaf.loaded) {
                const point = leaf.display(anchor.x,anchor.y)
                align(leaf,point.x,point.y,anchor.u*width,anchor.v*height)
            }
        }
        positioning = false
        Qt.callLater(requestVisible)
        if (selected) Qt.callLater(placeSelection)
    }
    function align(leaf, x, y, atX, atY) {
        const row = leaf.parent
        if (row.extent > width)
            panX = Math.max(0,Math.min(1,(leaf.offset+x-atX)/(row.extent-width)))
        surface.seek(row.y+leaf.y+y-atY-list.originY)
    }
    function resizeView() {
        if (!book.count || !focusPage) return
        if (tracking) dropViewport(true)
        surface.stop()
        positioning = true
        Qt.callLater(position)
    }
    function zoomAt(x,y,step) {
        anchor = capture(x,y)
        reader.zoomBy(step)
    }
    onModeChanged: resizeView()
    onWidthChanged: resizeView()
    onHeightChanged: resizeView()
    onScrollingChanged: resizeView()
    onZoomChanged: resizeView()
    Connections {
        target: canvas.book
        function onPageViewChanged() { canvas.resizeView() }
    }
    function screenStep(direction: int) {
        const next = Math.max(0,Math.min(surface.travel,surface.offset+direction*height*0.9))
        if (Math.abs(next-surface.offset) > 1 && (scrolling || surface.travel > 0)) {
            surface.seek(next)
            follow()
        } else if (!scrolling) reader.step(direction)
    }
    function follow(retry = true) {
        if (positioning || !book.count || !visible || !enabled) return
        const index = surface.offset <= 0 ? 0 :
            surface.offset >= surface.travel-0.5 ? list.count-1 :
            list.indexAt(list.width/2,list.contentY+list.height/2)
        const row = list.itemAtIndex(index)
        if (!row) {
            // A long rail jump can leave the old delegates before the new
            // ones have been laid out. Recheck once after the view refills.
            if (retry) Qt.callLater(follow,false)
            return
        }
        if (scrolling && index !== rowOf(focusPage)) {
            focusPage = startOf(index)
            book.browse(focusPage)
        }
        if (!tracking) {
            anchor = capture()
            settle.restart()
        }
    }
    // Express the viewport midpoint in thumbnail rows. A spread occupies
    // two rows in the strip even though it occupies one in the document.
    function previewCenter(): real {
        const start = reader.first-1
        const span = reader.visiblePages
        if (positioning) return start+span/2
        const middle = list.contentY+list.height/2-list.y
        const row = list.itemAtIndex(scrolling ? rowOf(displayedPage) : 0)
        if (!row || !row.height) return start+span/2
        return start+span*Math.max(0,Math.min(1,(middle-row.y)/row.height))
    }
    Timer {
        id: settle
        interval: 160
        onTriggered: {
            if (surface.coasting || list.moving || pan.pressed || rail.pressed) { restart(); return }
            if (canvas.focusPage && canvas.focusPage !== canvas.book.position)
                canvas.book.jump(canvas.focusPage)
            canvas.remember()
        }
    }

    // Visible page rectangles also drive the outline in the thumbnail strip.
    function leafFor(page: int): Item {
        const row = list.itemAtIndex(scrolling ? rowOf(page) : 0)
        if (!row || page < row.start || page >= row.start + row.span) return null
        return row.tile(reader.rtl ? row.span-1-(page-row.start) : page-row.start)
    }
    function region(page: int): rect {
        if (positioning || !book.count || (!scrolling && book.firstOf(page,mode) !== reader.first))
            return Qt.rect(0,0,0,0)
        const top = list.contentY
        const leaf = leafFor(page)
        if (!leaf || !leaf.width || !leaf.height) return Qt.rect(0,0,0,0)
        const x = leaf.x
        const y = list.y + leaf.parent.y + leaf.y - top
        const left = Math.max(0,-x/leaf.width)
        const upper = Math.max(0,-y/leaf.height)
        return Qt.rect(left,upper,Math.max(0,Math.min(1,(width-x)/leaf.width)-left),
                       Math.max(0,Math.min(1,(height-y)/leaf.height)-upper))
    }
    function centerOn(page: int, x: real, y: real) {
        if (positioning) position()
        const leaf = leafFor(page)
        if (!leaf) return
        align(leaf,x*leaf.width,y*leaf.height,width/2,height/2)
    }
    // The strip reports movement in page units. Preserve the point under
    // the pointer even when the visible rectangle is clipped by a page edge.
    function grabViewport(page: int): bool {
        const leaf = leafFor(page)
        if (!leaf || positioning || !enabled || droppedPage) return false
        stop()
        beforeDrag = capture()
        selected = 0
        trackCenter = (list.contentY + height/2 - leaf.parent.y - leaf.y)/leaf.height
        tracking = true
        return true
    }
    function moveViewport(page: int, dx: real, dy: real) {
        if (!tracking) return
        const leaf = leafFor(page) || leafFor(focusPage)
        if (!leaf) return
        if (leaf.parent.extent > width)
            panX = Math.max(0,Math.min(1,panX + dx*leaf.width/(leaf.parent.extent-width)))
        if (scrolling) {
            surface.seek(surface.offset + dy*leaf.height)
            return
        }
        // A paged view has just one row. Cross its boundary by spread,
        // including a separate cover and the final unpaired page.
        const row = rowOf(focusPage)
        const center = Math.max(0,Math.min(rows,row+trackCenter+dy))
        const next = Math.min(rows-1,Math.floor(center))
        trackCenter = center-next
        if (next !== row) {
            focusPage = startOf(next)
            book.browse(focusPage)
            list.forceLayout()
        }
        const target = leafFor(focusPage)
        if (target) surface.seek(target.y + trackCenter*target.height - height/2)
    }
    function dropViewport(cancelled: bool) {
        if (!tracking) return
        if (cancelled) {
            book.browse(book.position)
            reveal(book.position,beforeDrag)
        } else {
            if (focusPage !== book.position) {
                reader.pushJump(beforeDrag)
                droppedPage = focusPage
                book.jump(focusPage)
            }
            tracking = false
            remember()
        }
    }
    property int selected: 0
    property point selectedPoint
    function select(page: int, x: real, y: real) {
        reader.goTo(page)
        selected = page
        selectedPoint = Qt.point(x,y)
        Qt.callLater(placeSelection)
    }
    function placeSelection() {
        if (!selected || selected !== book.position || !book.available) return
        list.forceLayout()
        centerOn(selected,selectedPoint.x,selectedPoint.y)
        selected = 0
    }
    Connections {
        target: canvas.book
        function onPagesChanged() {
            if (canvas.droppedPage && (canvas.book.position === canvas.droppedPage || canvas.book.error))
                canvas.droppedPage = 0
            if (canvas.selected) Qt.callLater(canvas.placeSelection)
            if (canvas.book.position === canvas.focusPage && canvas.book.available && !canvas.positioning &&
                !canvas.tracking && !surface.coasting && !pan.pressed && !rail.pressed)
                Qt.callLater(canvas.remember)
        }
    }
    ListView {
        id: list
        objectName: "documentRows"
        width: parent.width
        height: parent.height
        y: Math.max(0,(height-contentHeight)/2)
        interactive: false
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: !canvas.book.count ? 0 : canvas.scrolling ? canvas.rows : 1
        onContentHeightChanged: Qt.callLater(canvas.requestVisible)
        onContentYChanged: {
            canvas.follow()
            Qt.callLater(canvas.requestVisible)
        }
        delegate: Item {
            id: row
            required property int index
            readonly property int start: canvas.scrolling ? canvas.startOf(index) : canvas.reader.first
            readonly property int span: start === canvas.book.count ? 1 : canvas.book.spanAt(start,canvas.mode)
            function tile(i: int): Item { return tiles.itemAt(i) }
            width: list.width
            readonly property var firstTile: tiles.count ? tiles.itemAt(0) : null
            readonly property var secondTile: tiles.count > 1 ? tiles.itemAt(1) : null
            readonly property real extent: (firstTile?.width ?? 0)+(secondTile?.width ?? 0)
            readonly property real tallest: Math.max(firstTile?.height ?? 0,secondTile?.height ?? 0)
            readonly property real startX: extent > width ? -(extent-width)*canvas.panX : (width-extent)/2
            height: canvas.scrolling && canvas.rows > 1 ? tallest+canvas.gap : Math.max(list.height,tallest)
            Repeater {
                id: tiles
                model: row.span
                DocumentImage {
                    id: leaf
                    required property int index
                    readonly property real offset: index ? row?.firstTile?.width ?? 0 : 0
                    page: row ? row.start + (canvas.reader.rtl ? row.span-1-index : index) : 0
                    reader: canvas.reader
                    book: canvas.book
                    highlights: canvas.reader.highlightPage === page ? canvas.reader.highlights : []
                    viewport: canvas.region(page)
                    readonly property real columnWidth: canvas.pageWidth/(row?.span || 1)
                    readonly property real fit: canvas.reader.view.fitWidth ? columnWidth
                        : Math.min(columnWidth,canvas.pageHeight*aspect)
                    width: fit*canvas.zoom
                    height: width/aspect
                    x: (row?.startX ?? 0)+offset
                    y: ((row?.height ?? 0)-height)/2
                    onLoadedChanged: if (loaded && page === canvas.focusPage && !canvas.tracking &&
                        !surface.coasting && !rail.pressed && !pan.pressed && !settle.running)
                            canvas.resizeView()
                }
            }
        }
    }
    ScrollSurface {
        id: surface
        anchors.fill: parent
        view: list
        estimatedExtent: true
        onVerticalInput: canvas.positioning = false
    }
    MouseArea {
        id: pan
        anchors.fill: parent
        property point start
        property point last
        property bool moved: false
        hoverEnabled: canvas.reader.pdf || canvas.reader.lens
        property Item selectedLeaf
        function link(x,y) {
            const leaf = canvas.hitTest(x,y)
            if (!leaf) return 0
            const p = leaf.mapFromItem(canvas,x,y)
            return leaf.linkAt(p.x,p.y)
        }
        cursorShape: canvas.reader.selecting ? Qt.IBeamCursor : !pressed && containsMouse && link(mouseX,mouseY)
                     ? Qt.PointingHandCursor : canvas.reader.magnified
                     ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.ArrowCursor
        onWheel: event => {
            const zooming = event.modifiers === Qt.ControlModifier
            if (!zooming && (canvas.scrolling || canvas.reader.magnified)) {
                event.accepted = false
                return
            }
            event.accepted = true
            if (!event.angleDelta.y || event.phase !== Qt.NoScrollPhase) return
            canvas.wheelAngle += event.angleDelta.y
            if (Math.abs(canvas.wheelAngle) < 120) return
            const step = canvas.wheelAngle > 0 ? 1 : -1
            canvas.wheelAngle = 0
            if (zooming) canvas.zoomAt(event.x,event.y,step)
            else canvas.reader.step(-step)
        }
        onPressed: event => {
            canvas.stop()
            start = last = Qt.point(event.x,event.y)
            moved = false
            selectedLeaf = canvas.reader.pdf && (canvas.reader.selecting || (event.modifiers & Qt.ShiftModifier))
                ? canvas.hitTest(event.x,event.y) : null
        }
        onPositionChanged: event => {
            if (!pressed) return
            if (!moved && Math.hypot(event.x-start.x,event.y-start.y) < Qt.styleHints.startDragDistance) return
            moved = true
            if (selectedLeaf) return
            const leaf = canvas.leafFor(canvas.focusPage)
            if (leaf && leaf.parent.extent > canvas.width)
                canvas.panX = Math.min(1,Math.max(0,canvas.panX+(last.x-event.x)/(leaf.parent.extent-canvas.width)))
            surface.seek(surface.offset+last.y-event.y)
            last = Qt.point(event.x,event.y)
        }
        onReleased: event => {
            if (selectedLeaf) {
                const a = selectedLeaf.mapFromItem(canvas,start)
                const b = selectedLeaf.mapFromItem(canvas,event.x,event.y)
                canvas.book.selectText(selectedLeaf.page,selectedLeaf.source(a.x,a.y),selectedLeaf.source(b.x,b.y))
                selectedLeaf = null
                return
            }
            if (!moved && link(event.x,event.y)) {
                canvas.reader.goTo(link(event.x,event.y))
                return
            }
            if (moved) {
                const distance = Math.abs(event.x-start.x)
                if (!canvas.scrolling && !canvas.reader.magnified &&
                        distance > Math.max(96,width*0.25) && distance > Math.abs(event.y-start.y))
                    canvas.reader.step((event.x < start.x ? 1 : -1)*(canvas.reader.rtl ? -1 : 1))
                else canvas.follow()
            } else if (Math.min(event.x,width-event.x) < width*0.12) {
                canvas.reader.step((event.x > width/2 ? 1 : -1)*(canvas.reader.rtl ? -1 : 1))
            } else canvas.toggleControls()
        }
    }
    Rectangle {
        visible: !!pan.selectedLeaf && pan.pressed && pan.moved
        x: Math.min(pan.start.x,pan.mouseX)
        y: Math.min(pan.start.y,pan.mouseY)
        width: Math.abs(pan.mouseX-pan.start.x)
        height: Math.abs(pan.mouseY-pan.start.y)
        color: "#448ab6df"
        border.color: "#885696ce"
    }
    Loader {
        active: canvas.reader.lens && pan.containsMouse
        sourceComponent: Rectangle {
            width: Math.min(240,canvas.width)
            height: Math.min(156,canvas.height)
            x: Math.max(0,Math.min(canvas.width-width,pan.mouseX-width/2))
            y: Math.max(0,Math.min(canvas.height-height,pan.mouseY-height/2))
            border.color: canvas.reader.scheme.accent
            color: canvas.reader.scheme.surround
            ShaderEffectSource {
                anchors.fill: parent
                anchors.margins: 3
                objectName: "magnifiedRegion"
                sourceItem: list
                sourceRect: Qt.rect(pan.mouseX-width/4,pan.mouseY-list.y-height/4,width/2,height/2)
                live: true
            }
        }
    }
    ScrollRail {
        id: rail
        surface: surface
        visible: surface.travel > 0
        height: parent.height
        width: 12
        anchors.right: parent.right
        handle: Rectangle {
            parent: rail
            width: 6
            radius: 3
            color: canvas.reader.scheme.accent
            height: Math.max(26,list.height*list.height/Math.max(list.contentHeight,list.height))
        }
    }
}
