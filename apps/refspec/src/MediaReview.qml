pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: review
    required property var pane
    readonly property var media: pane.source.media
    property bool bytes: false
    property real zoom: 0
    onMediaChanged: { zoom=0; bytes=false }
    readonly property bool byteView: media.type==="binary" || (media.type==="image" && bytes)
    readonly property bool holding: !!byteLoader.item?.holding
    spacing: 0
    RowLayout {
        visible: review.media.type==="image"
        Layout.margins: 6; spacing: 4
        Key { objectName: "showImage"; text: "Image"; lit: !review.bytes; onClicked: review.bytes=false }
        Key { objectName: "showBytes"; text: "Bytes"; lit: review.bytes; onClicked: review.bytes=true }
        Item { Layout.fillWidth: true }
        Key { text: "Fit"; enabled: !review.bytes; lit: !review.bytes && review.zoom===0; onClicked: review.zoom=0 }
        Key { text: "−"; enabled: !review.bytes && review.zoom>0.25; onClicked: review.zoom/=2 }
        Key {
            text: review.zoom ? review.zoom*100+"%" : "100%"
            enabled: !review.bytes; onClicked: review.zoom=1
        }
        Key { text: "+"; enabled: !review.bytes && review.zoom<8; onClicked: review.zoom=review.zoom ? review.zoom*2 : 1 }
    }
    Loader {
        id: byteLoader
        Layout.fillWidth: true; Layout.fillHeight: true
        active: review.byteView
        visible: active
        sourceComponent: Component { ByteReview { pane: review.pane } }
    }
    GridLayout {
        visible: !review.byteView
        columns: width>=580 ? 2 : 1; columnSpacing: 1; rowSpacing: 1
        Layout.fillWidth: true; Layout.fillHeight: true
        Repeater {
            model: review.byteView ? [] : review.media.sides || []
            delegate: Rectangle {
                id: side
                required property int index
                required property var modelData
                readonly property bool link: review.media.type==="gitlink"
                visible: !modelData.absent
                objectName: "mediaSide-"+index
                color: "#12181b"; clip: true
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: 1; Layout.preferredHeight: 1
                Label {
                    id: header
                    x: 10; width: parent.width-20; height: 30
                    color: side.index ? "#8fdfc0" : "#ffb294"; font.weight: Font.Bold
                    text: (side.index ? review.pane.rightName : review.pane.leftName)+"   "+
                          (side.link ? "Submodule" : Number(side.modelData.size).toLocaleString(Qt.locale(),"f",0)+" B   "+
                           (picture.status===Image.Ready ? picture.sourceSize.width+" × "+picture.sourceSize.height : ""))
                }
                Flickable {
                    id: area
                    anchors { top: header.bottom; bottom: parent.bottom; left: parent.left; right: parent.right }
                    clip: true; boundsBehavior: Flickable.StopAtBounds
                    contentWidth: Math.max(width,picture.width)
                    contentHeight: side.link ? linkInfo.implicitHeight : picture.height
                    Image {
                        id: picture
                        objectName: "previewImage-"+side.index
                        asynchronous: true; cache: false
                        source: side.modelData.url || ""
                        visible: !!side.modelData.url
                        onStatusChanged: if (status===Image.Error) review.bytes=true
                        width: visible ? (review.zoom ? sourceSize.width*review.zoom : area.width) : 0
                        height: visible ? (review.zoom ? sourceSize.height*review.zoom : area.height) : 0
                        x: (area.contentWidth-width)/2
                        fillMode: Image.PreserveAspectFit
                        smooth: review.zoom<=1
                    }
                    Label {
                        visible: !side.link && !side.modelData.url && !side.modelData.absent
                        x: 10; width: area.width-20; wrapMode: Text.Wrap
                        text: "No image preview. Choose Bytes to compare both files."
                    }
                    ColumnLayout {
                        id: linkInfo
                        visible: side.link; x: 10; width: parent.width-22
                        Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; mono: true; text: side.modelData.id || "" }
                        Label {
                            Layout.fillWidth: true; wrapMode: Text.Wrap
                            text: side.modelData.subject || "Commit unavailable locally"
                        }
                        Label {
                            Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#ffbc61"
                            text: side.modelData.note || ""; visible: !!text
                        }
                        Key { text: "Copy commit ID"; onClicked: review.Window.window.browser.copyText(side.modelData.id) }
                        Key {
                            visible: !!review.media.path; text: "Open submodule"
                            onClicked: review.Window.window.browser.visitProject(review.media.path)
                        }
                        Label {
                            objectName: "linkCommits-"+side.index
                            Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; mono: true
                            visible: side.link && !!side.modelData.changes?.length
                            text: visible ? (side.index ? "Added" : "Removed")+" · "+side.modelData.changes.length+
                                  "\n"+side.modelData.changes.join("\n") : ""
                        }
                    }
                }
                Rail { view: area }
            }
        }
    }
}
