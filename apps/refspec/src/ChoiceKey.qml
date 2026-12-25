pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls

Key {
    id: key
    required property var options
    required property string value
    property string emptyLabel: "Automatic"
    property real menuWidth: 390
    readonly property bool choosing: menu.visible
    signal chosen(string value)
    property bool fullWidth: false
    property string placeholder: "Choose…"
    text: fullWidth ? "" : "▾"
    down: pressed || choosing
    Label {
        visible: key.fullWidth
        anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 27
        anchors.topMargin: key.lift; anchors.bottomMargin: -key.lift
        text: key.value || key.placeholder; elide: Text.ElideMiddle
        color: key.finish.ink
    }
    Label {
        visible: key.fullWidth; height: parent.height; y: key.lift
        anchors.right: parent.right; anchors.rightMargin: 10; text: "▾"; color: key.finish.ink
    }
    onClicked: menu.visible ? menu.close() : menu.open()
    Controls.Popup {
        id: menu
        closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutsideParent
        y: key.mapToItem(null,0,key.height).y+height>key.Window.height-12 ? -height-3 : key.height+3
        x: key.width-width; width: Math.min(key.menuWidth,key.Window.width-24)
        height: items.implicitHeight+2*padding
        margins: 10; padding: 11; focus: true
        background: PopupFrame {}
        onOpened: { key.Window.window.activeChoice=key; items.begin() }
        onClosed: {
            const frame=key.Window.window
            if (frame?.activeChoice===key) frame.activeChoice=null
            if (frame && key.visible && key.enabled) key.forceActiveFocus()
        }
        contentItem: Picker {
            id: items
            currentValue: key.value
            prompt: key.hint; fieldName: "choiceSearch"
            maximumRows: 5; rowHeight: 32
            entries: menu.visible ? key.options.map(value=>({label:value || key.emptyLabel,value})) : []
            onChosen: entry=>{ key.chosen(entry.value); menu.close() }
        }
    }
}
