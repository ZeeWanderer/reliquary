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
    readonly property var lamp: symbol==="pull" ? Materials.incoming : symbol==="push" ? Materials.outgoing : null
    enum Kind { Utility, Command, Primary, Danger }
    property int kind: Key.Utility
    readonly property var finish: programmable ? Materials.utility :
        unavailable && !latched ? Materials.idle : pilot ? Materials.command :
        kind===Key.Danger ? Materials.danger : kind===Key.Primary ? Materials.primary :
        kind===Key.Command ? Materials.command : Materials.utility
    // The pressed stop is level with the panel. A latch travels one step
    // further, behind the lower lip. Keep the cap and its markings together.
    readonly property int lift: latched ? 1 : down || unavailable ? 0 : -1
    readonly property int legendOffset: lift+(pilot ? 2 : 0)
    implicitHeight: 34
    implicitWidth: !text && symbol ? 34 : Math.max(32,caption.implicitWidth+(symbol ? 44 : 24)+legendReserve)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.name: hint
    Accessible.checkable: pilot || checkable
    Accessible.checked: latched
    Accessible.description: hintDetail
    Tip { shown: (key.hovered || key.visualFocus) && key.hint!==key.text; text: key.hint; detail: key.hintDetail }

    // The strip is hottest at the center. Keep the reflected light
    // inside the shadow between the lens and the upper socket wall.
    component PilotLight: Rectangle {
        id: lens
        readonly property real shoulder: Math.min(0.2,16/Math.max(1,width))
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "#b5360e" }
            GradientStop { position: lens.shoulder; color: "#ff6b20" }
            GradientStop { position: 0.5; color: "#ffab45" }
            GradientStop { position: 1-lens.shoulder; color: "#ff6b20" }
            GradientStop { position: 1; color: "#b5360e" }
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: "#f7fff5a5" }
                GradientStop { position: 0.58; color: "#00ff7014" }
                GradientStop { position: 1; color: "#84940c01" }
            }
        }
        Rectangle {
            x: -2; y: -5; width: parent.width+4; height: 4; radius: 2
            gradient: Gradient {
                GradientStop { position: 0; color: "#00ff3908" }
                GradientStop { position: 0.5; color: "#19ff3908" }
                GradientStop { position: 1; color: "#51ff4508" }
            }
        }
    }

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
            x: 2; y: 2+key.lift; width: parent.width-4
            height: key.latched ? seat.openingBottom-y : key.height-4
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
            Rectangle {
                visible: key.pilot
                // Leave room for the symbol on short, tightly spaced diff keys.
                readonly property bool compact: !!key.symbol && !key.text && key.height<=32
                x: compact ? 6 : 5; y: compact ? 1 : 2
                width: parent.width-2*x; height: 4; radius: 1
                color: compact && !key.lit ? "#655f52" : "#46423b"
                border.color: compact && !key.lit ? "#393831" : "#111417"
                Loader {
                    anchors.fill: parent; anchors.margins: 1
                    active: !!key.lit
                    sourceComponent: PilotLight {}
                }
            }
            Loader {
                id: screen
                active: key.programmable
                anchors.fill: parent; anchors.margins: 3
                sourceComponent: Readout {
                    objectName: key.objectName+"Display"
                    backlight: key.legendLight
                    dimmed: !key.enabled
                    illuminated: !dimmed
                }
            }
        }
    }
    contentItem: Item {
        Label {
            id: caption
            anchors.centerIn: parent; anchors.verticalCenterOffset: key.legendOffset
            anchors.horizontalCenterOffset: key.symbol ? 11 : -key.legendReserve/2
            text: key.text; mono: key.programmable
            color: screen.item ? screen.item.ink : key.finish.ink
            font.weight: Font.Black; font.pixelSize: 13
        }
        Canvas {
            visible: !!key.symbol
            anchors.horizontalCenterOffset: key.text ? 18-key.width/2 : 0
            readonly property color ink: caption.color
            readonly property string glyph: key.symbol
            readonly property bool transfer: !!key.lamp
            readonly property var light: key.illuminated ? key.lamp : null
            onLightChanged: requestPaint()
            onInkChanged: requestPaint()
            onGlyphChanged: requestPaint()
            anchors.centerIn: parent; anchors.verticalCenterOffset: key.legendOffset
            width: transfer ? 72 : 18; height: width
            scale: transfer ? 0.25 : 1
            onPaint: {
                let c = getContext("2d")
                c.reset()
                if (transfer) c.scale(4,4)
                c.strokeStyle = ink
                c.lineWidth = transfer ? 1.8 : 1.7
                c.lineCap = "round"
                c.lineJoin = "round"
                c.beginPath()
                function stroke(x,y,u,v) { c.moveTo(x,y); c.lineTo(u,v) }
                switch (glyph) {
                case "menu":
                    for (const y of [4,9,14]) stroke(2,y,16,y)
                    break
                case "external":
                    c.moveTo(8,4); c.lineTo(2,4); c.lineTo(2,16); c.lineTo(14,16); c.lineTo(14,10)
                    stroke(8,10,16,2); stroke(10,2,16,2); stroke(16,2,16,8); break
                case "more":
                    c.fillStyle=ink
                    for (const x of [3,9,15]) { c.moveTo(x+1.6,9); c.arc(x,9,1.6,0,2*Math.PI) }
                    c.fill(); return
                case "filter":
                    c.moveTo(2,3); c.lineTo(16,3); c.lineTo(10.5,9); c.lineTo(10.5,14)
                    c.lineTo(7.5,16); c.lineTo(7.5,9); c.closePath(); break
                case "layout":
                    c.rect(2,2.5,14,13); stroke(7,3,7,15); stroke(7,9,16,9); break
                case "fetch":
                    stroke(9,2,9,11); stroke(5,7,9,11); stroke(9,11,13,7)
                    c.moveTo(2,11); c.lineTo(2,15); c.lineTo(16,15); c.lineTo(16,11); break
                case "newBranch":
                    c.moveTo(4,5); c.lineTo(4,13); c.moveTo(4,11); c.bezierCurveTo(4,8,12,12,12,8)
                    for (const y of [3.5,14.5]) { c.moveTo(5.6,y); c.arc(4,y,1.6,0,Math.PI*2) }
                    stroke(9,4,15,4); stroke(12,1,12,7); break
                case "branch":
                    c.moveTo(5,14); c.lineTo(5,4); c.moveTo(5,11); c.bezierCurveTo(6,8,13,12,13,5)
                    for (const point of [[5,3],[5,15],[13,4]]) {
                        c.moveTo(point[0]+1.8,point[1]); c.arc(point[0],point[1],1.8,0,Math.PI*2)
                    }
                    break
                case "pull": case "push": {
                    const up=glyph==="push"
                    if (!up) { c.translate(0,18); c.scale(1,-1) }
                    stroke(3,15,15,15)
                    stroke(9,2,9,11); stroke(4.4,6.6,9,2); stroke(9,2,13.6,6.6)
                    break
                }
                case "up": case "down":
                    if (key.symbol==="down") { c.translate(0,18); c.scale(1,-1) }
                    stroke(9,2,9,12); stroke(4,7,9,2); stroke(9,2,14,7); stroke(3,15,15,15); break
                case "patch":
                    c.rect(4,2,10,14); stroke(6,6,12,6); stroke(9,3.5,9,8.5); stroke(6,12,12,12); break
                case "terminal":
                    stroke(3,4,8,9); stroke(8,9,3,14); stroke(10,14,15,14); break
                case "editor":
                    stroke(5,5,1,9); stroke(1,9,5,13); stroke(13,5,17,9); stroke(17,9,13,13); stroke(10,3,8,15); break
                case "search":
                    c.arc(7,7,5,0,Math.PI*2); stroke(11,11,16,16); break
                case "log":
                    c.rect(3,2,12,14); for(let y of [6,9,12]) stroke(6,y,12,y); break
                case "stats":
                    stroke(3,3,3,15); stroke(3,15,16,15); stroke(7,12,7,8); stroke(11,12,11,5); stroke(15,12,15,3); break
                case "settings":
                    for(let y of [4,9,14]) {
                        const x=y===9?12:6
                        stroke(2,y,x-2,y); stroke(x+2,y,16,y); c.rect(x-1.5,y-1.5,3,3)
                    }
                    break
                case "stash":
                    c.rect(2,7,14,8); stroke(3,7,5,3); stroke(5,3,13,3); stroke(13,3,15,7); stroke(7,10,11,10); break
                case "bolt":
                    c.moveTo(11,1); c.lineTo(3,10); c.lineTo(8,10); c.lineTo(7,17); c.lineTo(15,7); c.lineTo(10,7); c.closePath(); break
                case "open":
                    c.moveTo(2,6); c.lineTo(2,3); c.lineTo(7,3); c.lineTo(9,5); c.lineTo(15,5)
                    c.lineTo(15,7); c.lineTo(4,7); c.lineTo(2,14); c.lineTo(14,14); c.lineTo(16,7)
                    stroke(2,6,2,14); break
                case "refresh":
                    c.arc(9,9,6,-0.6,4.8)
                    stroke(14,2,14,6); stroke(14,6,10,6); break
                case "head":
                    c.arc(9,9,5,0,2*Math.PI)
                    stroke(1,9,6,9); stroke(12,9,17,9); stroke(9,1,9,6); stroke(9,12,9,17); break
                case "copy":
                    c.rect(6,6,9,10); c.moveTo(3,12); c.lineTo(3,2); c.lineTo(11,2); break
                case "firstChange": case "prevChange": case "nextChange": case "lastChange":
                    if (key.symbol==="lastChange" || key.symbol==="nextChange") { c.translate(0,18); c.scale(1,-1) }
                    if (key.symbol==="firstChange" || key.symbol==="lastChange") stroke(3,2.5,15,2.5)
                    stroke(4,11,9,6); stroke(9,6,14,11); stroke(9,6,9,15); break
                case "line":
                    stroke(2,3,16,3); stroke(2,15,16,15); stroke(9,9,16,9)
                    stroke(1,9,6,9); stroke(4,6,7,9); stroke(7,9,4,12); break
                case "contextMore": case "contextLess":
                    stroke(2,4,9,4); stroke(2,9,6,9); stroke(2,14,9,14); stroke(10,9,16,9)
                    if (key.symbol==="contextMore") stroke(13,6,13,12)
                    break
                case "full":
                    c.rect(3,1.5,12,15); for (let i=5;i<=13;i+=4) stroke(6,i,12,i)
                    break
                case "syntax":
                    stroke(5,5,1.5,9); stroke(1.5,9,5,13)
                    stroke(13,5,16.5,9); stroke(16.5,9,13,13); stroke(11,3,7,15); break
                case "wrap":
                    stroke(2,4,16,4); stroke(2,9,13,9)
                    c.arc(13,11.5,2.5,-Math.PI/2,Math.PI/2)
                    stroke(13,14,7,14); stroke(10,11,7,14); stroke(7,14,10,17); break
                case "marks":
                    stroke(9,3,9,15); stroke(13,3,13,15); stroke(15,3,7,3)
                    c.arc(7,6.5,3.5,-Math.PI/2,Math.PI/2,true); stroke(7,10,9,10); break
                case "spaces":
                    stroke(2,7,2,11); stroke(2,11,16,11); stroke(16,11,16,7); stroke(4,16,14,2); break
                case "split":
                    c.rect(1.5,3,15,12); stroke(9,3,9,15); stroke(4,7,6,7); stroke(12,11,14,11); break
                case "plus": stroke(9,3,9,15); stroke(3,9,15,9); break
                case "close": stroke(4,4,14,14); stroke(4,14,14,4); break
                case "max": c.rect(3.5,3.5,11,11); break
                case "min": stroke(3,13,15,13); break
                case "prev": case "next":
                    if (key.symbol === "next") { c.translate(18,0); c.scale(-1,1) }
                    stroke(12,4,6,9); stroke(6,9,12,14); break
                }
                // The wall of the cutout stays dark against the ivory cap.
                // Both passes follow the same mask, with no spill onto the face.
                if (light) {
                    c.strokeStyle=light.edge
                    c.stroke()
                    c.lineWidth=1
                    c.strokeStyle=light.ink
                }
                c.stroke()
            }
        }
    }
}
