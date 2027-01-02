pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// The opening lives in the plane of the case. Translate one rigid face
// from that rectangle. Never size the face from the remaining travel.
Item {
    id: mount
    required property T.AbstractButton control
    property bool latched: false
    property int depth: 3
    property int corners: 5
    property color wall: "#20262c"
    property color well: "#101418"
    // A shaped key supplies its own contour but uses the same opening,
    // rigid travel and clipping plane as a rectangular key.
    property bool customOutline: false
    readonly property alias aperture: opening
    readonly property int travel: latched ? depth + (control.down ? 1 : 0) : control.down ? depth : 0
    readonly property int projection: depth - travel
    default property alias surface: face.data
    data: [
        Rectangle {
            visible: !mount.customOutline
            x: 0
            y: mount.depth
            width: mount.width
            height: mount.height - y
            radius: mount.corners + 1
            color: mount.well
            border.color: mount.control.visualFocus ? "#8dfce0" : "#0c0f13"
        },
        Rectangle {
            id: opening
            objectName: "keyOpening"
            x: 1
            y: 1 + mount.depth
            width: mount.width - 2
            height: mount.height - y - 1
            radius: mount.corners
            color: mount.customOutline ? "transparent" : mount.projection > 0 ? mount.wall : "#0c1014"
        },
        Item {
            width: mount.width
            height: opening.y + opening.height
            clip: mount.projection < 0
            Item {
                id: face
                objectName: "keyFace"
                x: opening.x
                y: opening.y - mount.projection
                width: opening.width
                height: opening.height
            }
        }
    ]
}
