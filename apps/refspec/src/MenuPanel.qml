pragma ComponentBehavior: Bound
import QtQuick
import "Commands.js" as Commands
import QtQuick.Templates as T

PopupFrame {
    id: panel
    required property var menu
    required property int depth
    required property int baseWidth
    required property var actions
    required property point origin
    required property string caption
    property int expanded: -1
    property bool preferLeft: false
    readonly property bool opensLeft: x+2*width-2>parent.width-7 || (preferLeft && x-width+2>=7)
    readonly property int inset: 8
    lifted: true
    readonly property bool icons: actions.some(a=>a.symbol || a.refKind)
    width: Math.min(baseWidth+Math.max(0,(Window.window?.work?.prefs?.uiSize || 14)-14)*12,parent.width-14)
    height: Math.min(parent.height-14,heading.height+2*inset+3+actions.reduce(
        (total,a,i)=>total+(a.detail || a.reason ? 47 : 31)+(i && a.group ? 6 : 0),0))
    x: Math.round(Math.max(7,Math.min(origin.x,parent.width-width-7)))
    y: Math.round(Math.max(7,Math.min(origin.y,parent.height-height-7)))

    // Make every visible row hittable as soon as the panel opens.
    // Restoring focus to an existing panel needs no layout pass.
    Component.onCompleted: items.forceLayout()
    function appendItems(entries) {
        const selected=items.currentIndex
        actions=actions.concat(entries)
        items.forceLayout()
        items.currentIndex=selected
    }
    function select(index,step) {
        for (let i=0;i<actions.length;++i) {
            index=(index+actions.length)%actions.length
            if (!actions[index].reason) {
                items.currentIndex=index
                items.positionViewAtIndex(index,ListView.Contain)
                return
            }
            index+=step
        }
    }
    function activate(selectFirst=true) {
        items.forceActiveFocus()
        // Enter a child by keyboard with a ready selection. A pointer
        // opening the same child has not pointed at any of its actions yet.
        if (!selectFirst) items.currentIndex=-1
        else if (items.currentIndex<0 || actions[items.currentIndex].reason) select(0,1)
    }
    function choose(index,keyboard=false) {
        const action=actions[index]
        if (!action || action.reason) return
        if (!action.children) { menu.invoke(action); return }
        items.currentIndex=index
        if (!items.currentItem) items.forceLayout()
        const row=items.currentItem
        if (row) menu.expand(panel,index,row.mapToItem(parent,0,row.gap).y-inset,keyboard)
    }
    function highlight(index) { if (items.currentIndex!==index) items.currentIndex=index }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
    Rectangle {
        anchors.fill: parent; anchors.margins: panel.inset; anchors.bottomMargin: panel.inset+3
        color: "#0c0e11"
        Readout {
            id: heading
            width: parent.width; height: visible ? 32 : 0
            visible: !!panel.caption
            Label {
                anchors.fill: parent; anchors.bottomMargin: 2
                text: panel.caption; color: heading.ink
                mono: true; font.pixelSize: 12; font.weight: Font.DemiBold
                leftPadding: 10; rightPadding: 10; elide: Text.ElideMiddle
            }
        }
        ListView {
            id: items
            anchors.fill: parent; anchors.topMargin: heading.height
            model: panel.actions; clip: true; boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: false
            Accessible.role: Accessible.PopupMenu
            Accessible.name: panel.caption
            onContentYChanged: if (panel.expanded>=0) panel.menu.trim(panel.depth+1)
            Keys.onPressed: event=>{
                const key=event.key
                const i=currentIndex
                const tree=panel.menu
                if (key===Qt.Key_Escape || key===Qt.Key_Left) {
                    if (panel.depth) tree.trim(panel.depth)
                    else if (key===Qt.Key_Escape) tree.close()
                } else if ([Qt.Key_Return,Qt.Key_Enter,Qt.Key_Space,Qt.Key_Right].includes(key)) {
                    if (i<0) panel.select(0,1)
                    else if (key!==Qt.Key_Right || panel.actions[i]?.children) panel.choose(i,true)
                } else if ([Qt.Key_Home,Qt.Key_End,Qt.Key_Down,Qt.Key_Up].includes(key)) {
                    tree.trim(panel.depth+1)
                    const step=key===Qt.Key_Home || key===Qt.Key_Down ? 1 : -1
                    const edge=key===Qt.Key_Home || key===Qt.Key_End || i<0
                    panel.select(edge ? (step>0 ? 0 : count-1) : i+step,step)
                } else return
                event.accepted=true
            }
            // One pointer route per list. Do not bind every cap to mouse motion.
            HoverHandler {
                id: cursor
                blocking: false
                property var last: null
                onHoveredChanged: {
                    if (hovered) track()
                    else { last=null; panel.menu.leave(panel) }
                }
                onPointChanged: if (hovered) track()
                function track() {
                    if (!panel.visible || !panel.menu.visible) return
                    const p=point.position
                    const i=items.indexAt(p.x+items.contentX,p.y+items.contentY)
                    if (i<0) { last=null; panel.menu.leave(panel); return }
                    const to=items.mapToItem(panel.parent,p.x,p.y)
                    if (last && to.x===last.x && to.y===last.y) return
                    const from=last
                    last=to
                    panel.menu.hover(panel,i,from,to)
                }
            }
            delegate: T.AbstractButton {
                id: option
                required property int index
                required property var modelData
                objectName: "menu-"+modelData.label
                Accessible.role: Accessible.MenuItem
                text: modelData.label
                enabled: !modelData.reason
                Accessible.description: modelData.reason || (modelData.children ? "Submenu" : "")
                width: menuRail.rowWidth
                height: gap+(modelData.reason || modelData.detail ? 47 : 31)
                readonly property int gap: modelData.group && index ? 6 : 0
                readonly property bool current: ListView.isCurrentItem && enabled
                Accessible.selected: current
                readonly property bool danger: !!modelData.danger
                readonly property color ink: !enabled ? "#9da3ae" : danger ? "#ffb5a1" : current ? "#ffdb9a" : "#edf0f3"
                readonly property int travel: down ? 1 : 0
                topPadding: gap+travel
                leftPadding: panel.icons || modelData.editor ? 40 : 15; rightPadding: 12; bottomPadding: 0
                focusPolicy: Qt.NoFocus
                onClicked: panel.choose(index)
                background: Item {
                    Rectangle {
                        visible: option.gap>0
                        width: parent.width; y: 1; height: 4
                        color: panel.Window.window?.skin?.Toolbar || "#45464e"
                        Rectangle { width: parent.width; height: 1; color: "#36ffffff" }
                    }
                    // Shallow graphite keys share a bed. The legend and the
                    // bevel travel together on press, inside a fixed slot.
                    Rectangle {
                        x: 7; y: option.gap+option.travel
                        width: parent.width-x; height: parent.height-option.gap-1
                        gradient: Gradient {
                            GradientStop { position: 0; color: option.danger ? (option.current ? "#854940" : "#563d3e") : option.current ? "#545658" : "#333841" }
                            GradientStop { position: 1; color: option.danger ? (option.current ? "#522f2a" : "#3b2d30") : option.current ? "#393a3e" : "#252a31" }
                        }
                        Rectangle {
                            width: parent.width; height: 1
                            color: option.down ? "#40000000" : option.current ? "#6ee4d4b9" : "#20ffffff"
                        }
                    }
                    Rectangle {
                        x: 2; y: option.gap+5; height: parent.height-option.gap-11; width: 3; radius: 1
                        color: !option.current ? "#24292c" : option.danger ? "#ff815c" : "#ffbd61"
                    }
                }
                contentItem: Item {
                    Loader {
                        x: -25; y: 7; active: !!option.modelData.symbol
                        sourceComponent: KeySymbol {
                            glyph: option.modelData.symbol || ""
                            weight: 1.45
                            ink: "#d5dae1"
                        }
                    }
                    Loader {
                        x: -24; y: 8; active: !!option.modelData.refKind
                        sourceComponent: RefMark {
                            kind: option.modelData.refKind || ""
                            strokeColor: kind==="current" ? "#89e5c3" : kind==="remotes" ? "#a8cfe8" :
                                         kind==="tags" ? "#cab7e0" : "#dacfb0"
                        }
                    }
                    Image {
                        visible: !!source.toString()
                        x: -25; y: 6; width: 19; height: 19
                        source: option.modelData.image || ""; smooth: true
                    }
                    Label {
                        visible: !!option.modelData.editor && !option.modelData.image
                        x: -25; height: 31; text: "‹/›"; color: "#8cc7ed"; mono: true
                    }
                    Label {
                        width: parent.width-shortcut.width-4; height: 31
                        elide: option.modelData.refKind ? Text.ElideMiddle : Text.ElideRight
                        text: option.text; color: option.ink
                    }
                    Label {
                        visible: !!text; y: 25; height: 19; width: parent.width
                        text: option.modelData.reason || option.modelData.detail || ""; elide: Text.ElideMiddle; font.pixelSize: 12; color: "#b4b9c5"
                    }
                    Label {
                        id: shortcut
                        anchors.right: parent.right; height: parent.height
                        text: option.modelData.children ? (panel.opensLeft ? "◂" : "▸") : Commands.display(option.modelData.key || "")
                        mono: !option.modelData.children; font.pixelSize: option.modelData.children ? 15 : 11
                        color: option.current ? option.ink : "#c5cbd4"
                    }
                }
            }
        }
        Rail { id: menuRail; view: items }
    }
}
