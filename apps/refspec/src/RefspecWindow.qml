pragma ComponentBehavior: Bound
import QtQuick
import "Commands.js" as Commands
import QtQuick.Layouts
import "Actions.js" as Actions
import "Materials.js" as Materials
import Reliquary.Desktop

Window {
    id: frame
    flags: chrome.flags
    WindowChrome { id: chrome; Component.onCompleted: attach(frame) }
    color: "transparent"
    readonly property int rim: placement.framed ? 19 : 5
    readonly property alias headerHeight: header.height
    readonly property alias placement: positioner
    readonly property var skin: Materials.shell(frame["work"]?.prefs || {})
    property bool showName: true
    property alias leadingContent: leading.data
    property alias titleContent: strip.data

    readonly property alias hints: hints
    Hint { id: hints; frame: frame }

    property Item activeChoice
    readonly property bool menuVisible: !!context.item?.visible || !!activeChoice
    function showMenu(owner,point,title,entries) {
        const at=owner.mapToItem(contentItem,point.x,point.y)
        context.active=true
        return context.item.present(owner,at,title,entries)
    }
    function dismissMenuExcept(owner) {
        if (context.item?.visible && context.item.owner!==owner) context.item.close()
    }
    Loader { id: context; active: false; sourceComponent: ActionMenu {} }
    WindowPlacement { id: positioner }
    property var hotkeys: []
    property bool blockHelp: menuVisible || referenceVisible
    readonly property bool referenceVisible: !!reference.item?.visible
    Hotkey { host: frame; sequence: "F11"; label: "Toggle full screen"; onActivated: frame.placement.toggleFullscreen() }
    Hotkey { host: frame; available: !!Commands.fullscreen; sequence: Commands.fullscreen; label: "Toggle full screen"; onActivated: frame.placement.toggleFullscreen() }
    Hotkey { host: frame; available: !!Commands.minimize; sequence: Commands.minimize; label: "Minimize"; onActivated: frame.placement.minimize() }
    Hotkey { host: frame; command: "shortcuts"; available: !frame.blockHelp; onActivated: frame.showReference("shortcuts") }

    function shortcutRows() {
        const rows=[]
        const focus=activeFocusItem
        // ListView gives focus to its current delegate. Its parent may
        // handle navigation even when the delegate has no bindings.
        for (let item=focus;item;item=item.parent) {
            if (item.localKeys) {
                rows.push(...item.localKeys())
                break
            }
            if (item.cursorPosition!==undefined) break
        }
        if (focus?.cursorPosition!==undefined && focus.selectedText!==undefined) {
            for (const entry of Actions.edit(focus))
                if (entry) rows.push(["Text editing",entry.label,Commands.display(entry.key)])
        }
        for (const binding of hotkeys)
            if (binding.enabled) rows.push([binding.scope,binding.label,binding.nativeText])
        const scopes=Array.from(new Set(rows.map(row=>row[0])))
        const sorted=[]
        for (const scope of scopes) sorted.push(...rows.filter(row=>row[0]===scope))
        return sorted
    }
    Loader {
        id: reference
        active: false
        sourceComponent: ReferencePanel { host: frame }
    }
    function showReference(action,browser=null) {
        const keys=action==="shortcuts" ? shortcutRows() : []
        reference.active=true
        reference.item.present(action,browser,keys)
    }

    Rectangle {
        anchors.fill: parent; color: "#121316"; radius: frame.placement.framed ? 17 : 0
        Rectangle {
            anchors.fill: parent; anchors.bottomMargin: frame.placement.framed ? 5 : 0
            radius: parent.radius; border.color: frame.skin.WindowBorder
            gradient: Gradient {
                GradientStop { position: 0; color: "#83858c" }
                GradientStop { position: 0.008; color: Qt.lighter(frame.skin.Toolbar,1.24) }
                GradientStop { position: 0.10; color: frame.skin.Toolbar }
                GradientStop { position: 0.85; color: Qt.darker(frame.skin.Toolbar,1.22) }
                GradientStop { position: 1; color: Qt.darker(frame.skin.Toolbar,1.50) }
            }
        }
        Repeater {
            model: frame.placement.framed ? 2 : 0
            delegate: Column {
                required property int index
                x: index === 0 ? 5 : frame.width-15
                y: chrome.nativeControls ? header.height : 16
                spacing: 7
                component Screw: Rectangle {
                    width: 10; height: 10; radius: 5; color: "#262832"; border.color: "#72747a"
                    Rectangle { anchors.centerIn: parent; rotation: -38; width: 6; height: 2; color: "#0d1013" }
                }
                Screw {}
                Column {
                    height: frame.height-parent.y-56; spacing: 3; clip: true
                    Repeater {
                        model: Math.floor(parent.height/7)
                        Rectangle { width: 10; height: 4; radius: 1; color: "#202126" }
                    }
                }
                Screw {}
            }
        }
    }
    Item {
        id: header
        x: frame.rim+10; width: frame.width-2*x; height: Materials.titleHeight
        // Put the drag surface behind the controls so tabs retain their gestures.
        Item {
            anchors.fill: parent
            TapHandler { onDoubleTapped: frame.placement.toggleMaximized() }
            DragHandler { target: null; onActiveChanged: if (active) frame.startSystemMove() }
        }
        RowLayout {
            objectName: "headerControls"
            anchors.fill: parent; spacing: 6
            anchors.leftMargin: Math.max(0,chrome.leadingInset+12-header.x)
            RowLayout { id: leading; visible: children.length>0 }
            Image { source: "qrc:/refspec.svg"; sourceSize: Qt.size(Materials.tabHeight,Materials.tabHeight) }
            Label {
                visible: frame.showName; text: "REFSPEC"; mono: true
                font.letterSpacing: 2; font.pixelSize: 17; Layout.rightMargin: 8
            }
            Item { id: strip; Layout.fillWidth: true; Layout.fillHeight: true }
            Key {
                objectName: "windowMinimize"; symbol: "min"; hint: "Minimize"
                visible: !chrome.nativeControls
                Layout.leftMargin: 12
                KeySeparator { x: -10 }
                onClicked: frame.placement.minimize()
            }
            Key {
                objectName: "windowMaximize"; symbol: "max"; hint: frame.placement.framed ? "Maximize" : "Restore"
                visible: !chrome.nativeControls
                onClicked: frame.placement.toggleMaximized()
            }
            Key {
                objectName: "windowClose"; symbol: "close"; hint: "Close window"
                visible: !chrome.nativeControls
                onClicked: frame.close()
            }
        }
    }
    Repeater {
        model: frame.placement.framed && !chrome.nativeControls ? [Qt.TopEdge,Qt.LeftEdge,Qt.RightEdge,Qt.BottomEdge,Qt.TopEdge | Qt.LeftEdge,Qt.TopEdge | Qt.RightEdge,Qt.BottomEdge | Qt.LeftEdge,Qt.BottomEdge | Qt.RightEdge] : []
        ResizeHandle {
            host: frame; z: 2
            width: diagonal ? 15 : horizontal ? 6 : frame.width-30
            height: diagonal ? 15 : vertical ? 6 : frame.height-30
            x: horizontal ? (isLeft ? 0 : frame.width-width) : 15
            y: vertical ? (isTop ? 0 : frame.height-height) : 15
        }
    }
}
