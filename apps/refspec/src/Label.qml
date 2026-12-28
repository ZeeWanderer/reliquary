import QtQuick
import "Materials.js" as Materials

Text {
    property bool mono: false
    readonly property var typography: Window.window?.work?.prefs
    font.family: mono ? typography?.codeFont || Materials.codeFont : typography?.uiFont || Materials.uiFont
    font.pixelSize: typography?.uiSize || Materials.uiSize
    color: Window.window?.skin?.FG1 || "#dce0e5"
    textFormat: Text.PlainText
    elide: Text.ElideRight
    verticalAlignment: Text.AlignVCenter
}
