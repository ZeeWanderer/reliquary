pragma ComponentBehavior: Bound
import QtQuick

// The frame and both pages of a swipe share one set of mipmapped scans.
// Keep the previous image and its calibration together while decoding a change.
Item {
    id: material
    required property string finish
    required property real inset
    required property real header
    readonly property real railDepth: inset / 2
    property bool frozen: false
    property bool initialized: false
    property Image panel
    property Image pending
    readonly property alias plank: plank
    readonly property alias detail: detail
    readonly property string activeFinish: panel?.species ?? ""
    visible: false

    // A departing page is a frozen texture. Publish a ready scan and
    // calibration together only after that texture is no longer in use.
    Component {
        id: scan
        Image {
            required property string species
            source: "qrc:/resources/wood/" + (species==="apple" ? "apple-panel" : species) + ".png"
            mipmap: true
            cache: false
            asynchronous: true
            onStatusChanged: if (status===Image.Ready || status===Image.Error) Qt.callLater(material.publish)
        }
    }
    function publish() {
        if (!pending || pending.species!==finish) return
        if (pending.status===Image.Error) {
            pending.destroy()
            pending=null
            return
        }
        if (pending.status!==Image.Ready || (panel && frozen)) return
        const previous=panel
        panel=pending
        pending=null
        panel.objectName="shelfGrain"
        if (previous) previous.destroy()
    }
    function requestScan() {
        if (pending) {
            pending.destroy()
            pending=null
        }
        if (finish && finish!==activeFinish)
            pending=scan.createObject(material,{species:finish})
    }
    Component.onCompleted: {
        initialized=true
        requestScan()
    }
    onFinishChanged: if (initialized) requestScan()
    onFrozenChanged: if (!frozen) publish()
    Image {
        id: plank
        source: "qrc:/resources/wood/apple-plank.png"
        asynchronous: true
        mipmap: true
    }
    Image {
        id: detail
        source: "qrc:/resources/wood/maple-detail.png"
        asynchronous: true
        mipmap: true
    }
}
