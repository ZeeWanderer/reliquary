pragma ComponentBehavior: Bound
import QtQuick
import Library.Reader
import Reliquary.Desktop

Rectangle {
    id: overview
    required property var reader
    required property ReaderDocument book
    color: reader.scheme.surround
    readonly property int columns: Math.min(6, Math.max(2,Math.floor(grid.width/170)))
    function request() {
        const top = Math.max(0,Math.floor(surface.offset/grid.cellHeight)*columns)
        book.previewRange(top,top+(Math.ceil(height/grid.cellHeight)+1)*columns)
    }
    Component.onCompleted: Qt.callLater(function() {
        grid.positionViewAtIndex(book.position-1,GridView.Center)
        overview.request()
    })
    GridView {
        id: grid
        objectName: "documentOverview"
        anchors { fill: parent; margins: 12; rightMargin: 22 }
        clip: true
        interactive: false
        cellWidth: width/overview.columns
        cellHeight: Math.max(180,height/4)
        model: overview.book.count
        onContentYChanged: Qt.callLater(overview.request)
        onWidthChanged: Qt.callLater(overview.request)
        onHeightChanged: Qt.callLater(overview.request)
        delegate: Rectangle {
            id: tile
            required property int index
            width: grid.cellWidth-4
            height: grid.cellHeight-4
            radius: 5
            color: index+1 === overview.book.position ? overview.reader.scheme.selection :
                click.containsMouse ? overview.reader.scheme.stock : "transparent"
            DocumentImage {
                id: thumbnail
                reader: overview.reader
                book: overview.book
                small: true
                page: tile.index+1
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(tile.width-14,(tile.height-34)*aspect)
                height: width/aspect
                y: (tile.height-height-20)/2
            }
            Text {
                text: overview.book.label(tile.index+1)
                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 4 }
                width: parent.width
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
                color: overview.reader.scheme.accent
                textFormat: Text.PlainText
            }
            MouseArea {
                id: click
                anchors.fill: parent
                hoverEnabled: true
                onClicked: overview.reader.goTo(tile.index+1)
            }
        }
    }
    ScrollSurface { id: surface; anchors.fill: grid; view: grid }
    ScrollRail {
        surface: surface
        anchors.right: parent.right
        width: 12
        height: parent.height
        visible: surface.travel > 0
        handle: Rectangle {
            parent: rail
            width: 6
            height: Math.max(24,grid.height*grid.height/Math.max(1,grid.contentHeight))
            color: overview.reader.scheme.accent
            radius: 3
        }
        id: rail
    }
}
