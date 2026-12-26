import QtQuick
import "Materials.js" as Materials

Text {
    property bool mono: false
    property bool serif: false
    property bool caps: false
    textFormat: Text.PlainText
    font.family: mono ? "Liberation Mono" : serif ? "Liberation Serif" : "Lato"
    font.pixelSize: caps ? 11 : 15
    font.bold: caps
    font.letterSpacing: caps ? 1.2 : 0
    font.capitalization: caps ? Font.AllUppercase : Font.MixedCase
    color: (Window.window?.printingFinish ?? Materials.builtin("classic").printing).body
    elide: Text.ElideRight
    verticalAlignment: Text.AlignVCenter
}
