pragma ComponentBehavior: Bound
import QtQuick
import Library.Reader

// The outer item is the displayed sheet, including rotation and trim.
// Everything inside paper uses original, unrotated page coordinates.
Item {
    id: sheet
    required property var reader
    required property ReaderDocument book
    required property int page
    property bool small: false
    property var highlights: []
    property rect viewport: Qt.rect(0,0,0,0)
    property alias loaded: image.loaded
    readonly property bool swapped: reader.view.rotation % 2 === 1
    readonly property rect crop: reader.view.trim && image.loaded ? book.crop(page) : Qt.rect(0,0,1,1)
    readonly property real natural: image.aspect*crop.width/crop.height
    readonly property real aspect: swapped ? 1/natural : natural
    readonly property var links: !small && loaded && reader.pdf ? book.links(page) : []
    clip: true

    function source(x: real, y: real): point {
        const p = image.mapFromItem(sheet,x,y)
        return Qt.point(p.x/image.width,p.y/image.height)
    }
    function display(x: real, y: real): point {
        return image.mapToItem(sheet,x*image.width,y*image.height)
    }
    function linkAt(x: real, y: real): int {
        const p = source(x,y)
        for (const link of links) {
            const r = link.box
            if (r.x <= p.x && p.x <= r.x+r.width && r.y <= p.y && p.y <= r.y+r.height)
                return link.page
        }
        return 0
    }

    Rectangle {
        id: paper
        anchors.centerIn: parent
        width: sheet.swapped ? sheet.height : sheet.width
        height: sheet.swapped ? sheet.width : sheet.height
        rotation: 90*(sheet.reader.view.rotation || 0)
        color: sheet.loaded ? "white" : sheet.reader.scheme.stock
        ReaderLeaf {
            id: image
            objectName: sheet.small ? "thumbnail"+sheet.page : "sheet"+sheet.page
            document: sheet.book
            number: sheet.page
            thumbnail: sheet.small
            tone: sheet.reader.view.tone || 0
            width: paper.width/sheet.crop.width
            height: paper.height/sheet.crop.height
            x: -sheet.crop.x*width
            y: -sheet.crop.y*height
            Loader {
                anchors.fill: parent
                active: !sheet.small && sheet.loaded && sheet.viewport.width > 0 && sheet.viewport.height > 0 &&
                        (width*Screen.devicePixelRatio > 1450 || height*Screen.devicePixelRatio > 2010)
                sourceComponent: Item {
                    id: detail
                    readonly property rect area: {
                        const v = sheet.viewport
                        const a = sheet.source(v.x*sheet.width,v.y*sheet.height)
                        const b = sheet.source((v.x+v.width)*sheet.width,(v.y+v.height)*sheet.height)
                        return Qt.rect(Math.min(a.x,b.x),Math.min(a.y,b.y),Math.abs(b.x-a.x),Math.abs(b.y-a.y))
                    }
                    onAreaChanged: reload.restart()
                    onWidthChanged: reload.restart()
                    onHeightChanged: reload.restart()
                    readonly property real dpr: Screen.devicePixelRatio
                    onDprChanged: reload.restart()
                    Connections {
                        target: sheet
                        function onPageChanged() { reload.restart() }
                    }
                    Timer {
                        id: reload
                        interval: 140
                        running: true
                        onTriggered: {
                            const r = detail.area
                            const dpr = detail.dpr
                            patch.rect = r
                            patch.detail(r,Qt.size(Math.ceil(r.width*detail.width*dpr),Math.ceil(r.height*detail.height*dpr)))
                        }
                    }
                    ReaderLeaf {
                        id: patch
                        objectName: "documentDetail"+sheet.page
                        property rect rect
                        visible: !reload.running
                        patch: true
                        number: sheet.page
                        document: sheet.book
                        tone: image.tone
                        x: rect.x*parent.width
                        y: rect.y*parent.height
                        width: rect.width*parent.width
                        height: rect.height*parent.height
                    }
                }
            }
            Repeater {
                model: sheet.highlights
                Rectangle {
                    required property rect modelData
                    x: modelData.x*image.width
                    y: modelData.y*image.height
                    width: modelData.width*image.width
                    height: modelData.height*image.height
                    color: "#77ffbf28"
                    border.color: "#9a945115"
                }
            }
        }
    }
    Text {
        visible: !sheet.small && !sheet.loaded
        anchors.centerIn: parent
        color: sheet.reader.scheme.accent
        text: sheet.book.ready(sheet.page,1) ? "Page unavailable" : sheet.page
    }
}
