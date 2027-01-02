pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials

Rectangle {
    id: badge
    required property var ref
    required property int limit
    objectName: "badge-"+ref.kind+"-"+ref.name
    readonly property bool current: ref.kind==="current"
    readonly property var finish: current ? Materials.checkout : ref.kind==="remotes" ? Materials.remote :
                                  ref.kind==="tags" ? Materials.tag : Materials.branch
    readonly property color ink: finish.ink
    // Keep the branch readable first. The cloud remains a separate
    // menu target even when the remote name no longer fits beside it.
    readonly property int nameWidth: Math.ceil(name.implicitWidth)+26
    readonly property int remoteWidth: Math.ceil(origin.implicitWidth)+25
    readonly property bool fullRemote: !!ref.upstream && nameWidth+remoteWidth<=limit
    readonly property int suffix: ref.upstream ? (fullRemote ? remoteWidth : 21) : 0
    readonly property bool shortened: name.truncated || (!!ref.upstream && !fullRemote)
    readonly property bool hovered: pointer.hovered
    readonly property bool overRemote: hovered && remoteAt(pointer.point.position.x)
    function remoteAt(x) { return suffix>0 && x>=width-suffix }
    function refAt(x) { return remoteAt(x) ? ref.upstream : ref }
    HoverHandler { id: pointer; blocking: false }
    width: Math.min(limit,nameWidth+suffix); height: 19; radius: 3
    color: hovered && !overRemote ? Qt.tint(finish.face,"#18ffffff") : finish.face
    border.color: finish.edge
    RefMark { x: 3; y: 2; kind: badge.ref.kind; strokeColor: badge.ink }
    Rectangle {
        visible: badge.suffix>0
        x: badge.width-badge.suffix; y: 1; width: Math.max(0,badge.suffix-1); height: badge.height-2
        radius: 2; topLeftRadius: 0; bottomLeftRadius: 0
        color: badge.overRemote ? "#324a58" : "#202d35"
        Rectangle { width: 1; height: parent.height; color: badge.finish.edge }
        RefMark { x: 3; y: 1; kind: "remotes"; strokeColor: Materials.remote.ink }
        Label {
            id: origin
            visible: badge.fullRemote; x: 19; height: parent.height
            text: badge.ref.upstream?.remote || ""
            color: Materials.remote.ink; font.pixelSize: 11; font.bold: true
        }
    }
    Label {
        id: name
        x: 20; width: Math.max(0,parent.width-x-5-badge.suffix); height: parent.height
        text: badge.ref.name; elide: Text.ElideMiddle
        color: badge.ink; font.weight: badge.current ? Font.Black : Font.Bold; font.pixelSize: 12
    }
}
