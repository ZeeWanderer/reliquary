pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C
import QtQuick.Shapes
import "Keys.js" as Legends

C.AbstractButton {
    id: button
    required property var modelData
    required property real unit
    readonly property string keyId: modelData.code
    readonly property bool round: !!modelData.round
    readonly property string name: Legends.title(keyId)
    property bool swatch: false
    property bool latched: false
    property bool fixedBlock: false
    property bool muted: false
    property bool selected: false
    property color markerColor: "transparent"
    property color glow
    property real power: 1
    readonly property bool lit: power > 0
    // Center the full travel of the round control in the 28 px strip.
    // Reserve four pixels between its opening and the function row.
    readonly property int row: round ? -14 - Math.round(height / 2) : Math.round(modelData.y * unit)

    // Round shared edges once in board coordinates. The end of
    // the adjacent key is the start of Enter's lower stem.
    readonly property int notch: modelData.notch ? Math.round((modelData.x + modelData.notch) * unit) - x : 0
    readonly property int split: Math.round((modelData.y + 1) * unit) - row
    x: Math.round(modelData.x * unit + (round ? (unit - width) / 2 : 0))
    y: row
    width: round ? Math.min(18, Math.round(unit * .64)) : Math.round((modelData.x + modelData.w) * unit) - x
    height: round ? width + 2 : Math.round((modelData.y + (modelData.h ?? 1)) * unit) - row
    hoverEnabled: true
    padding: 0

    function intersects(left, top, right, bottom) {
        return x < right && x + width > left && y < bottom && y + height > top
            && (!notch || top < y + split || right > x + notch);
    }

    // One continuous contour for each layer, with a rounded inside
    // corner. Inset the stroke so its outside edge stays on the grid.
    component Outline: Shape {
        id: contour
        required property real notch
        required property real shoulder
        required property real radius
        property alias fill: shape.fillColor
        property alias stroke: shape.strokeColor
        property alias lineWidth: shape.strokeWidth
        property alias shading: shape.fillGradient
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            id: shape
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: {
                    const edge = Math.max(0, contour.lineWidth / 2);
                    const r = Math.max(0, contour.radius - edge);
                    const inner = Math.min(r, contour.notch / 2);
                    const stem = edge + contour.notch;
                    const shoulder = contour.shoulder - edge;
                    const right = contour.width - edge;
                    const bottom = contour.height - edge;
                    return "M" + (edge + r) + " " + edge
                        + " H" + (right - r) + " q" + r + " 0 " + r + " " + r
                        + " V" + (bottom - r) + " q0 " + r + " " + (-r) + " " + r
                        + " H" + (stem + r) + " q" + (-r) + " 0 " + (-r) + " " + (-r)
                        + " V" + (shoulder + inner) + " q0 " + (-inner) + " " + (-inner) + " " + (-inner)
                        + " H" + (edge + inner) + " q" + (-inner) + " 0 " + (-inner) + " " + (-inner)
                        + " V" + (edge + r) + " q0 " + (-r) + " " + r + " " + (-r) + " Z";
                }
            }
        }
    }

    background: KeyMount {
        id: mount
        control: button
        customOutline: button.notch > 0
        latched: button.latched
        corners: button.round ? Math.round(width / 2) : button.swatch ? 3 : 4
        depth: button.round ? 2 : Math.min(4, Math.max(2, Math.round(button.unit * .11)))
        wall: button.swatch ? Qt.darker(button.glow, 1.92) : Qt.tint("#191f26", Qt.alpha(button.glow, button.power * .52))
        well: button.swatch ? "#101418" : Qt.tint("#0b1016", Qt.alpha(button.glow, button.power * .83))
        Rectangle {
            id: cap
            readonly property color topShade: button.swatch ? Qt.lighter(button.glow, 1.22) : Qt.tint("#373e48", Qt.alpha(button.glow, button.power * .36))
            readonly property color centerShade: button.swatch ? button.glow : Qt.tint("#222831", Qt.alpha(button.glow, button.power * .19))
            readonly property color bottomShade: button.swatch ? Qt.darker(button.glow, 1.16) : Qt.tint("#2a3038", Qt.alpha(button.glow, button.power * .29))
            anchors.fill: parent
            radius: mount.corners
            color: "transparent"
            border.color: button.selected ? "#fffdf4" : button.hovered ? "#b7c2c9" : button.swatch ? "#25ffffff" : Qt.tint("#484e56", Qt.alpha(button.glow, button.power * .62))
            border.width: mount.customOutline ? 0 : button.selected ? 2 : 1
            gradient: mount.customOutline ? null : coating
            Gradient {
                id: coating
                GradientStop { position: 0; color: cap.topShade }
                GradientStop { position: .52; color: cap.centerShade }
                GradientStop { position: 1; color: cap.bottomShade }
            }
            Loader {
                id: decoration
                active: mount.customOutline || button.fixedBlock
                anchors.fill: parent
                anchors.margins: mount.customOutline ? 0 : 3
                sourceComponent: mount.customOutline ? stepped : stripes
            }
            Component {
                id: stepped
                Item {
                    Component.onCompleted: button.containmentMask = mask
                    QtObject {
                        id: mask
                        function contains(p: point): bool {
                            return p.x >= 0 && p.x < button.width && p.y >= 0 && p.y < button.height
                                && (p.y < button.split || p.x >= button.notch);
                        }
                    }
                    // Only the face travels. Keep the case and the
                    // opening outside the moving face's clip.
                    Outline {
                        parent: mount.aperture
                        anchors.fill: parent
                        anchors.margins: -1
                        notch: button.notch
                        shoulder: button.split - mount.depth
                        radius: mount.corners + 1
                        fill: mount.well
                        stroke: button.visualFocus ? "#8dfce0" : "#0c0f13"
                    }
                    Outline {
                        parent: mount.aperture
                        anchors.fill: parent
                        notch: button.notch
                        shoulder: button.split - mount.depth - 2
                        radius: mount.corners
                        fill: mount.projection > 0 ? mount.wall : "#0c1014"
                        lineWidth: -1
                    }
                    Outline {
                        id: molded
                        anchors.fill: parent
                        notch: button.notch
                        shoulder: button.split - mount.depth - 2
                        radius: mount.corners
                        stroke: cap.border.color
                        lineWidth: button.selected ? 2 : 1
                        shading: LinearGradient {
                            y2: molded.height
                            GradientStop { position: 0; color: cap.topShade }
                            GradientStop { position: .52; color: cap.centerShade }
                            GradientStop { position: 1; color: cap.bottomShade }
                        }
                    }
                }
            }
            Rectangle {
                visible: !button.round
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 6
                y: 1
                height: 1
                color: "#18ffffff"
            }
            Component {
                id: stripes
                Item {
                    clip: true
                    Repeater {
                        model: Math.max(0, Math.ceil((parent.width + parent.height) / 8))
                        Rectangle {
                            required property int index
                            x: index * 8 - parent.height / 2
                            y: -parent.height / 2
                            width: 3
                            height: parent.height * 2
                            rotation: 45
                            color: "#43000000"
                        }
                    }
                }
            }
            Ink {
                id: legend
                visible: !button.round
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: button.notch / 2
                text: button.swatch ? Legends.compact(button.keyId) : Legends.label(button.keyId)
                width: parent.width - button.notch - 1
                horizontalAlignment: Text.AlignHCenter
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 7
                font.family: "Lato"
                font.weight: Font.Black
                font.pixelSize: button.swatch ? 11 : Math.round(Math.max(text.length > 2 ? 8 : 10, Math.min(22, button.unit * (text.length > 2 ? .24 : text.length === 2 ? .285 : .35))))
                color: button.swatch ? (button.glow.hslLightness > .57 || button.glow.g > .65 ? "#10151a" : "#ffffff")
                    : button.muted ? "#777e85" : button.lit ? Qt.tint("#919ba6", Qt.alpha(Qt.lighter(button.glow, 1.14), button.power)) : "#adb5bc"
            }
            Loader {
                active: button.round
                anchors.centerIn: parent
                sourceComponent: Shape {
                    objectName: "roundGlyph"
                    width: 16
                    height: 16
                    scale: Math.min(cap.width, cap.height) * .65 / 16
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        fillColor: Legends.filled(button.keyId) ? strokeColor : "transparent"
                        strokeWidth: 2
                        joinStyle: ShapePath.RoundJoin
                        capStyle: ShapePath.RoundCap
                        strokeColor: legend.color
                        PathSvg { path: Legends.symbol(button.keyId) }
                    }
                }
            }
            Rectangle {
                visible: button.markerColor.a > 0
                width: button.round ? 5 : Math.max(6, Math.round(button.unit * .18))
                height: width
                radius: width / 2
                x: parent.width - width - (button.round ? 0 : 2)
                y: button.round ? 0 : 2
                border.color: "#0f1113"
                color: button.markerColor
            }
            Rectangle {
                visible: !button.swatch && button.keyId === "SPACEBAR"
                anchors.centerIn: parent
                radius: 2
                width: parent.width * .23
                height: 3
                opacity: .25 + button.power * .75
                color: button.glow
            }
        }
    }
}
