pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Multitap.Panel

Item {
    id: cap
    required property T.Control control
    required property bool down
    property color face: "#575864"
    property int corners: 8
    property bool recessed: false
    property bool latched: false
    // The fixed aperture sits at the base of the raised key. A press
    // consumes its exposed wall. Only a latched cap goes below the lip.
    readonly property int travel: latched ? Faceplate.KeyDrop+(down?2:1) : down?Faceplate.KeyDrop-1:0
    readonly property int openingBottom: height+Faceplate.KeyDrop
    readonly property color plastic: control.enabled ? face : Qt.tint(face, "#78303039")

    // The long keys have the same end radius as the round ones. A narrower
    // cutout keeps the reflection along their straight edge quiet.
    Rectangle {
        visible: cap.recessed
        readonly property int inset: cap.width > cap.height ? 3 : 4
        x: -inset; y: -1
        width: cap.width+2*inset; height: cap.openingBottom+4
        radius: cap.corners+inset; antialiasing: true
        gradient: Gradient {
            GradientStop { position: 0; color: "#17171e" }
            GradientStop { position: 0.72; color: "#191920" }
            GradientStop { position: 1; color: cap.width>cap.height?"#666672":"#81818d" }
        }
    }
    Rectangle {
        x: cap.recessed ? -2 : -1
        y: Faceplate.KeyDrop-1
        width: cap.width-2*x; height: cap.openingBottom-y+1
        radius: cap.corners-x; color: cap.recessed?"#101016":"#15151c"; antialiasing: true
    }
    Rectangle {
        objectName: "keyOpening"
        y: Faceplate.KeyDrop; width: cap.width; height: cap.height
        radius: cap.corners; antialiasing: true
        color: "#14141b"
        gradient: cap.latched ? null : wall
        Gradient {
            id: wall
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Qt.darker(cap.plastic,1.35) }
            GradientStop { position: 0.22; color: Qt.darker(cap.plastic,1.62) }
            GradientStop { position: 1; color: Qt.darker(cap.plastic,1.91) }
        }
    }
    // Only the near lip occludes the moving face.
    Item {
        width: cap.width; height: cap.openingBottom
        clip: cap.latched
        Rectangle {
            objectName: "keyFace"
            y: cap.travel; width: cap.width; height: cap.height
            radius: cap.corners; antialiasing: true
            gradient: Gradient {
                GradientStop { position: 0; color: cap.latched?Qt.darker(cap.plastic,1.85):Qt.lighter(cap.plastic,cap.recessed?1.62:1.36) }
                GradientStop { position: 0.12; color: Qt.lighter(cap.plastic,(cap.latched?1.02:cap.recessed?1.26:1.16)+(cap.control.hovered && !cap.down?0.16:0)) }
                GradientStop { position: 0.8; color: cap.plastic }
                GradientStop { position: 1; color: Qt.darker(cap.plastic,cap.latched?1.24:1.1) }
            }
        }
    }
    Rectangle {
        visible: cap.control.visualFocus
        x: -2; y: -1; width: cap.width+4; height: cap.openingBottom+3
        radius: cap.corners+2; color: "transparent"; border.color: "#fff2bc"; antialiasing: true
    }
}
