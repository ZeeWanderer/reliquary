import QtQuick
import "Materials.js" as Materials
import QtQuick.Templates as T
import "Actions.js" as Actions
import QtQuick.Controls.Basic as Controls
import Reliquary.Desktop

Rectangle {
    id: field
    property alias text: edit.text
    property alias placeholder: edit.placeholderText
    property alias readOnly: edit.readOnly
    property alias editor: edit
    property bool mono: false
    readonly property var typography: Window.window?.work?.prefs
    FontMetrics { id: metrics; font: edit.font }
    color: "#101516"; border.color: edit.activeFocus ? "#be904c" : "#070b0f"; radius: 3
    Flickable {
        id: viewport
        anchors.fill: parent; anchors.margins: 3; clip: true
        boundsBehavior: Flickable.StopAtBounds
        Controls.TextArea.flickable: Controls.TextArea {
            id: edit
            T.ContextMenu.menu: null
            T.ContextMenu.onRequested: p=>edit.Window.window.showMenu(edit,p,"",Actions.edit(edit))
            color: "#e0e5e8"; placeholderTextColor: "#9daab7"; selectionColor: "#735536"
            font.pixelSize: field.mono ? field.typography?.fontSize || 13 : field.typography?.uiSize || Materials.uiSize
            font.family: field.mono ? field.typography?.codeFont || Materials.codeFont : field.typography?.uiFont || Materials.uiFont
            tabStopDistance: metrics.advanceWidth(" ")*(field.typography?.tabWidth || 4)
            textFormat: TextEdit.PlainText; wrapMode: TextEdit.Wrap; selectByMouse: true; persistentSelection: readOnly; rightPadding: rail.trackWidth+4
            background: null
        }
    }
    Rail { id: rail; view: viewport }
}
