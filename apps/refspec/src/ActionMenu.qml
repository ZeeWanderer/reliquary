pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls

Controls.Popup {
    id: menu
    objectName: "actionMenu"
    parent: Controls.Overlay.overlay
    popupType: Controls.Popup.Item
    focus: true; modal: true; dim: false; padding: 8; margins: 7
    closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutside
    property Item owner
    property string caption
    property var actions: []
    width: Math.min(298,parent.width-14)
    height: Math.min(parent.height-14,items.contentHeight+heading.height+18)
    background: PopupFrame {}
    function present(source,point,title,options) {
        const entries=options.filter(a=>a && a.run)
        if (!entries.length) return
        owner=source
        caption=title
        actions=entries
        items.forceLayout()
        x=Math.max(7,Math.min(point.x,parent.width-width-7))
        y=Math.max(7,Math.min(point.y,parent.height-height-7))
        open()
        items.currentIndex=0
        items.positionViewAtBeginning()
        items.forceActiveFocus()
    }
    function appendItems(entries) {
        const selected=items.currentIndex
        actions=actions.concat(entries)
        items.forceLayout()
        items.currentIndex=selected
    }
    function choose(index) {
        const action=actions[index]
        if (!action || action.reason) return
        const valid=owner && owner.visible && owner.enabled
        close()
        if (valid) action.run()
    }
    onClosed: { actions=[]; owner=null }
    onOwnerChanged: if (!owner && visible) close()
    contentItem: Item {
        Label {
            id: heading
            width: parent.width; height: text ? 29 : 0
            text: menu.caption; color: "#ffbf65"; font.pixelSize: 12; font.weight: Font.Black
            leftPadding: 10; rightPadding: 10; elide: Text.ElideMiddle
        }
        ListView {
            id: items
            anchors.fill: parent; anchors.topMargin: heading.height
            model: menu.actions; clip: true; boundsBehavior: Flickable.StopAtBounds
            keyNavigationWraps: true
            Accessible.role: Accessible.PopupMenu
            Accessible.name: menu.caption
            Keys.onPressed: event=>{
                if (event.key===Qt.Key_Home) { currentIndex=0; positionViewAtBeginning(); event.accepted=true }
                if (event.key===Qt.Key_End) { currentIndex=count-1; positionViewAtEnd(); event.accepted=true }
            }
            Keys.onReturnPressed: menu.choose(currentIndex)
            Keys.onEnterPressed: menu.choose(currentIndex)
            Keys.onSpacePressed: menu.choose(currentIndex)
            Keys.onEscapePressed: menu.close()
            delegate: Controls.AbstractButton {
                id: option
                required property int index
                required property var modelData
                objectName: "menu-"+modelData.label
                Accessible.role: Accessible.MenuItem
                text: modelData.label
                enabled: !modelData.reason
                Accessible.description: modelData.reason || ""
                width: menuRail.rowWidth
                height: topPadding+(modelData.reason || modelData.detail ? 47 : 31)
                topPadding: modelData.group && index ? 6 : 0
                leftPadding: modelData.editor ? 35 : 10; rightPadding: 10; bottomPadding: 0
                focusPolicy: Qt.NoFocus
                onHoveredChanged: if (hovered) items.currentIndex=index
                onClicked: menu.choose(index)
                background: Item {
                    Rectangle { visible: option.topPadding>0; x: 6; y: 2; width: parent.width-12; height: 1; color: "#494d55" }
                    Rectangle {
                        anchors.fill: parent; anchors.topMargin: option.topPadding; radius: 3
                        color: option.ListView.isCurrentItem ? "#55412a" : "transparent"
                    }
                }
                contentItem: Item {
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
                        text: option.text; color: !option.enabled ? "#a7adb6" : option.modelData.danger ? "#ffaa92" : option.ListView.isCurrentItem ? "#ffcc84" : "#e0e2e8"
                    }
                    Label {
                        visible: !!text; y: 25; height: 19; width: parent.width
                        text: option.modelData.reason || option.modelData.detail || ""; elide: Text.ElideMiddle; font.pixelSize: 12; color: "#b4b9c5"
                    }
                    Label {
                        id: shortcut
                        anchors.right: parent.right; height: parent.height
                        text: option.modelData.key || ""; mono: true; font.pixelSize: 11; color: "#bbc1c9"
                    }
                }
            }
        }
        Rail { id: menuRail; view: items }
    }
}
