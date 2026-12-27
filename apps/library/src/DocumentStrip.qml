pragma ComponentBehavior: Bound
import QtQuick
import Library.Reader
import Reliquary.Desktop

Rectangle {
    id: strip
    required property ReaderDocument book
    required property DocumentCanvas canvas
    readonly property var scheme: canvas.reader.scheme
    color: scheme.stock
    readonly property int pitch: Math.round(width*1.26 + 26)
    readonly property int current: canvas.displayedPage
    readonly property real midpoint: visible ? canvas.previewCenter()*pitch : 0
    readonly property int topIndex: Math.floor(surface.offset/pitch)
    function request() {
        if (!book) return
        if (!visible || !book.count) { book.previewRange(0,0); return }
        book.previewRange(topIndex,topIndex+Math.ceil(height/pitch)+2)
    }
    function follow() {
        if (!visible || !book.count || !current || canvas.tracking || rail.pressed) return
        // Keep some context on either side. Move only at the edges of this
        // band so a wheel tick doesn't make the whole strip jump a tile.
        const span = canvas.reader.visiblePages*pitch
        const center = span <= height ? midpoint : (current-0.5)*pitch
        const margin = Math.min(height/2,Math.max(height/4,span))
        const offset = Math.max(center+margin-height,Math.min(surface.offset,center-margin))
        surface.stop()
        if (offset !== surface.offset) surface.seek(Math.round(offset))
    }
    function refit() {
        list.forceLayout()
        follow()
        request()
    }
    onVisibleChanged: Qt.callLater(refit)
    onPitchChanged: Qt.callLater(refit)
    onHeightChanged: Qt.callLater(refit)
    onTopIndexChanged: Qt.callLater(request)
    onMidpointChanged: Qt.callLater(follow)
    onCurrentChanged: Qt.callLater(follow)
    Connections {
        target: strip.book
        function onOpened() { Qt.callLater(strip.refit) }
    }
    ListView {
        id: list
        objectName: "thumbnailList"
        anchors.fill: parent
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        model: strip.visible ? strip.book.count : 0
        delegate: Item {
            id: tile
            required property int index
            readonly property int number: index+1
            readonly property rect region: strip.canvas.region(number)
            readonly property bool selected: number === strip.current
            width: list.width
            height: strip.pitch
            Rectangle {
                anchors.fill: parent
                anchors.margins: 3
                anchors.rightMargin: rail.visible ? 12 : 3
                radius: 4
                color: tile.selected ? strip.scheme.selection : seek.containsMouse ? strip.scheme.surround : "transparent"
                border.color: tile.selected ? strip.scheme.rule : "transparent"
            }
            Item {
                id: frame
                width: Math.min(tile.width-26,(tile.height-37)*preview.aspect)
                height: width/preview.aspect
                x: Math.round((tile.width-width-(rail.visible ? 9 : 0))/2)
                y: (tile.height-21-height)/2
                DocumentImage {
                    id: preview
                    small: true
                    reader: strip.canvas.reader
                    book: strip.book
                    page: tile.number
                    anchors.fill: parent
                }
                Rectangle {
                    id: outline
                    objectName: "viewport"+tile.number
                    visible: tile.region.height > 0 && tile.region.width > 0
                    color: "#1fffc76e"
                    border.width: 2
                    border.color: strip.scheme.dark ? "#ffca72" : "#a45c13"
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 2
                        color: "transparent"
                        border.color: "#beffffff"
                        visible: parent.width > 6 && parent.height > 6
                    }
                    x: tile.region.x*frame.width
                    y: tile.region.y*frame.height
                    width: tile.region.width*frame.width
                    height: tile.region.height*frame.height
                }
                MouseArea {
                    id: seek
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    readonly property bool overOutline: outline.visible && mouseX >= outline.x &&
                        mouseX < outline.x+outline.width && mouseY >= outline.y && mouseY < outline.y+outline.height
                    cursorShape: pressed && strip.canvas.tracking ? Qt.ClosedHandCursor
                               : overOutline ? Qt.OpenHandCursor : Qt.PointingHandCursor
                    Accessible.role: Accessible.Button
                    Accessible.name: "Page "+tile.number
                    Accessible.onPressAction: strip.canvas.reader.goTo(tile.number)
                    property point last
                    property bool dragged: false
                    property bool grabbed: false
                    onPressed: event => {
                        surface.stop()
                        last = Qt.point(event.x,event.y)
                        dragged = false
                        grabbed = overOutline && strip.canvas.grabViewport(tile.number)
                    }
                    onPositionChanged: event => {
                        if (!pressed || !strip.canvas.tracking) return
                        const dx = event.x-last.x, dy = event.y-last.y
                        if (!dragged && Math.hypot(dx,dy) < 2) return
                        dragged = true
                        strip.canvas.moveViewport(tile.number,dx/width,dy/height)
                        last = Qt.point(event.x,event.y)
                    }
                    onReleased: event => {
                        if (grabbed && !strip.canvas.tracking) return
                        strip.canvas.dropViewport(false)
                        if (!dragged && containsMouse)
                            strip.canvas.select(tile.number,event.x/width,event.y/height)
                        else if (dragged) Qt.callLater(strip.follow)
                    }
                    onCanceled: strip.canvas.dropViewport(true)
                }
            }
            Text {
                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 6 }
                anchors.horizontalCenterOffset: rail.visible ? -4 : 0
                text: strip.book.label(tile.number)
                textFormat: Text.PlainText
                width: parent.width-12
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                color: strip.scheme.accent
                font { pixelSize: 13; bold: tile.selected }
            }
        }
    }
    ScrollSurface { id: surface; anchors.fill: parent; view: list; blocked: strip.canvas.tracking }
    ScrollRail {
        id: rail
        visible: surface.travel > 0
        surface: surface
        width: 11
        height: parent.height
        anchors.right: parent.right
        handle: Rectangle {
            parent: rail
            width: 5
            radius: 3
            color: strip.scheme.accent
            opacity: rail.overGrip || rail.pressed ? 1 : 0.63
            height: Math.max(22,list.height*list.height/Math.max(list.height,list.contentHeight))
        }
    }
    Rectangle { anchors.right: parent.right; height: parent.height; width: 1; color: strip.scheme.rule }
}
