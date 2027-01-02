import QtQuick

Text {
    property bool stamp: false
    property bool display: false
    textFormat: Text.PlainText
    color: display ? "#94eed8" : stamp ? "#c2c8ca" : "#f4efe2"
    font.family: display ? "Hack" : "Lato"
    font.pixelSize: stamp ? 11 : 15
    font.weight: stamp ? Font.Black : Font.Bold
    font.letterSpacing: stamp ? 1.7 : 0.15
    font.capitalization: stamp ? Font.AllUppercase : Font.MixedCase
    verticalAlignment: Text.AlignVCenter
    elide: Text.ElideRight
}
