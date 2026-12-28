import QtQuick
import "Materials.js" as Materials
import QtQuick.Templates as T
import "Actions.js" as Actions
import QtQuick.Controls.Basic as Controls

Controls.TextField {
    id: field
    T.ContextMenu.menu: null
    T.ContextMenu.onRequested: p=>field.Window.window.showMenu(field,p,"",Actions.edit(field))
    property bool search: true
    selectByMouse: true
    leftPadding: search ? 30 : 10; rightPadding: 9
    font.family: Window.window?.work?.prefs?.uiFont || Materials.uiFont
    font.pixelSize: (Window.window?.work?.prefs?.uiSize || Materials.uiSize)-1
    color: "#e6e9ec"; placeholderTextColor: "#9ca6af"
    selectionColor: "#995c25"
    implicitHeight: 29
    background: Rectangle {
        color: "#0e1314"; radius: 4
        border.color: field.activeFocus ? "#e9ad5c" : "#090b0c"
        Rectangle {
            visible: field.search; x: 10; y: 8; width: 10; height: 10; radius: 5
            color: "transparent"; border.width: 1.5; border.color: "#899398"
            Rectangle { x: 7; y: 10; rotation: 48; width: 7; height: 1.5; color: "#899398" }
        }
    }
}
