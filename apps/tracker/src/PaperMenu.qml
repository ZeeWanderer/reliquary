import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic

Menu {
    id: menu
    readonly property var paperFinish: parent?.Window.window?.paperFinish ?? Materials.builtin("classic").paper
    delegate: PaperItem {
        visible: subMenu?.listed ?? true
        symbol: subMenu?.symbol || ""
    }
    cascade: true
    overlap: -3
    property string symbol: ""
    property bool listed: true
    property bool nested: false
    property bool contextMenu: nested
    readonly property int gutter: contextMenu ? 42 : 31
    function toggle() { if (visible) close(); else open() }
    closePolicy: Popup.CloseOnEscape | (contextMenu ? Popup.CloseOnPressOutside : Popup.CloseOnPressOutsideParent)
    // Keep the root menu active while a child is open or dismissed with Escape.
    onAboutToShow: if (!nested) ApplicationWindow.window.activeMenu = menu
    onClosed: {
        const win = ApplicationWindow.window
        if (win && win.activeMenu === menu) win.activeMenu = null
    }
    popupType: Popup.Item
    width: 246
    padding: 6
    verticalPadding: 9
    margins: 9
    background: Item {
        Rectangle { anchors.fill: parent; anchors.topMargin: 5; anchors.bottomMargin: -5; radius: 5; color: "#660f1f19" }
        Rectangle {
            anchors.fill: parent; anchors.topMargin: 3; anchors.bottomMargin: -3
            radius: 4; color: menu.paperFinish.menuEdge; border.color: "#6b5130"
        }
        Rectangle {
            anchors.fill: parent; color: menu.paperFinish.menu; radius: 4; border.color: "#80663c"
            Image { anchors.fill: parent; anchors.margins: 1; opacity: menu.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
            Rectangle { x: menu.gutter-5; y: 1; width: 1; height: parent.height-2; color: "#83ae533f" }
            Rectangle { x: menu.gutter-2; y: 1; width: 1; height: parent.height-2; color: "#49ae533f" }
        }
    }
}
