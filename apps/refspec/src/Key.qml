pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls
import "Materials.js" as Materials

Controls.AbstractButton {
    id: key
    property string symbol: ""
    property int legendReserve: 0
    property bool illuminated: false
    // Lock the input during a read or write without changing the cap's
    // material or making a whole bank of keys appear to move together.
    property bool available: true
    property bool blocked: false
    enabled: available && !blocked
    readonly property bool unavailable: !enabled && (!blocked || !available)
    readonly property alias legendFont: caption.font
    property string hint: text
    property string hintDetail: ""
    // null means a plain key. Both positions of a selector have a lens.
    property var lit: null
    readonly property bool pilot: lit!==null && lit!==undefined
    readonly property bool latched: checked || !!lit
    property int legendLight: -1
    readonly property bool programmable: legendLight>=0
    // The toolbar editor uses these same symbols on ordinary selector keys.
    property var lamp: null
    property color pilotColor: Window.window?.skin?.pilotLight || Materials.lightDefaults.pilotLight
    enum Kind { Utility, Command, Primary, Danger }
    property int kind: Key.Utility
    readonly property var finish: programmable ? Materials.utility :
        unavailable && !latched ? Materials.idle : pilot ? Materials.command :
        kind===Key.Danger ? Materials.danger : kind===Key.Primary ? Materials.primary :
        kind===Key.Command ? Materials.command : Materials.utility
    // Both stops allow one pixel of travel. The fixed lower lip hides
    // more of the recessed cap until release trips the latch.
    readonly property int lift: latched ? (down ? 2 : 1) : (down || (unavailable && !programmable) ? 0 : -1)
    readonly property int legendOffset: lift+(pilot ? 2 : 0)
    implicitHeight: Materials.keyHeight
    implicitWidth: !text && symbol ? Materials.keyHeight : Math.max(32,caption.implicitWidth+(symbol ? 44 : Materials.keyPadding)+legendReserve)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.name: hint
    Accessible.checkable: pilot || checkable
    Accessible.checked: latched
    Accessible.description: hintDetail
    Tip { shown: (key.hovered || key.visualFocus) && key.hint!==key.text; text: key.hint; detail: key.hintDetail }

    background: KeySeat {
        id: seat
        latched: key.latched
        focused: key.visualFocus
        Rectangle {
            visible: key.lift<0
            x: 1; y: parent.height-4; width: parent.width-2; height: 5; radius: 2
            color: "#55000000"
        }
        Rectangle {
            visible: key.lift<0
            anchors.fill: parent; anchors.margins: 2; anchors.bottomMargin: 1
            radius: 3; color: Qt.darker(key.finish.bottom,1.85)
        }
        Rectangle {
            parent: seat.aperture
            objectName: "keyFace"
            x: 2; y: 2+key.lift; width: parent.width-4
            height: key.height-4
            radius: 3
            border.color: key.latched ? Qt.darker(key.finish.edge,1.18) : key.finish.edge
            gradient: Gradient {
                GradientStop { position: 0; color: key.finish.top }
                GradientStop { position: 1; color: key.finish.bottom }
            }
            Rectangle {
                x: 2; y: 1; width: parent.width-4; height: 1
                color: "#fff"; opacity: key.lift<0 ? (key.finish===Materials.command ? 0.46 : 0.18) : 0.08
            }
            Rectangle {
                anchors.fill: parent; radius: 3; color: "white"
                opacity: key.hovered && key.enabled && !key.down ? 0.07 : 0
            }
            Rectangle {
                visible: key.latched
                anchors.fill: parent; radius: 3
                gradient: Gradient {
                    GradientStop { position: 0; color: "#b0080b0f" }
                    GradientStop { position: 0.21; color: "#25080b0f" }
                    GradientStop { position: 0.89; color: "#00080b0f" }
                    GradientStop { position: 1; color: "#75080b0f" }
                }
            }
            Loader {
                id: pilotSlot
                active: key.pilot
                readonly property bool compact: !!key.symbol && !key.text && key.height<=32
                x: compact ? 6 : 5; y: compact ? 1 : 2
                width: parent.width-2*x; height: 4
                sourceComponent: Rectangle {
                    radius: 1
                    color: key.lit || !pilotSlot.compact ? "#46423b" : "#655f52"
                    border.color: key.lit || !pilotSlot.compact ? "#111417" : "#393831"
                    Loader {
                        active: !!key.lit
                        x: -5; y: -6; width: parent.width+10; height: 16
                        sourceComponent: Indicator { strip: true; tint: key.pilotColor }
                    }
                }
            }
            Loader {
                // The 12 px lens follows the cap's 3 px corner radius. The
                // quad has 10 px of clearance for light beyond each edge.
                active: !!key.lamp
                anchors.right: parent.right; anchors.rightMargin: -10; y: -10
                width: 32; height: 32
                sourceComponent: Indicator {
                    objectName: key.objectName+"Lens"
                    tint: key.lamp.light
                    power: key.illuminated ? 1 : 0
                }
            }
            Loader {
                id: screen
                active: key.programmable
                anchors.fill: parent; anchors.margins: 3
                sourceComponent: Readout {
                    objectName: key.objectName+"Display"
                    backlight: key.legendLight
                    illuminated: !!key.text
                    dimmed: key.unavailable
                    Label {
                        anchors.fill: parent; anchors.leftMargin: 3; anchors.rightMargin: 3
                        horizontalAlignment: Text.AlignHCenter
                        text: key.text; mono: true; color: parent.ink
                        font.weight: Font.DemiBold; font.pixelSize: 13
                        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10
                    }
                }
            }
        }
    }
    contentItem: Item {
        Label {
            id: caption
            visible: !key.programmable
            anchors.centerIn: parent; anchors.verticalCenterOffset: key.legendOffset
            anchors.horizontalCenterOffset: key.symbol ? 11 : -key.legendReserve/2
            text: key.text; mono: key.programmable
            color: screen.item ? screen.item.ink : key.finish.ink
            font.weight: Materials.mac ? Font.Bold : Font.Black; font.pixelSize: Materials.keySize
        }
        KeySymbol {
            visible: !!key.symbol
            anchors.horizontalCenterOffset: key.text ? 18-key.width/2 : key.lamp ? -1 : 0
            ink: caption.color; glyph: key.symbol
            anchors.centerIn: parent; anchors.verticalCenterOffset: key.legendOffset+(key.lamp ? 1 : 0)
        }
    }
}
