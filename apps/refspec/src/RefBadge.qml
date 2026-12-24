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
    readonly property int suffix: ref.upstream ? (limit>origin.implicitWidth+87 ? origin.implicitWidth+22 : 20) : 0
    function refAt(x) { return suffix && x>=width-suffix ? ref.upstream : ref }
    width: Math.min(limit,name.implicitWidth+27+suffix); height: 19; radius: 3
    color: finish.face
    border.color: finish.edge
    Rectangle { x: 18; y: 1; height: parent.height-2; width: 1; color: parent.border.color }
    RefMark { x: 2; y: 2; kind: badge.ref.kind; strokeColor: badge.ink }
    Rectangle {
        visible: badge.suffix>0
        x: badge.width-badge.suffix; y: 1; width: Math.max(0,badge.suffix-1); height: badge.height-2
        radius: 2; color: Materials.remote.face
        RefMark { x: 2; y: 1; kind: "remotes"; strokeColor: Materials.remote.ink }
        Label {
            id: origin
            visible: badge.suffix>20; x: 18; height: parent.height
            text: badge.ref.upstream?.remote || ""
            color: Materials.remote.ink; font.pixelSize: 11; font.bold: true
        }
    }
    Label {
        id: name
        x: 22; width: Math.max(0,parent.width-x-4-badge.suffix); height: parent.height
        text: badge.ref.name; elide: Text.ElideMiddle
        color: badge.ink; font.weight: badge.current ? Font.Black : Font.Bold; font.pixelSize: 12
    }
}
