import QtQuick

PopoverButton {
    height: 35
    font.pixelSize: 14
    id: swatch
    required property var modelData
    required property color sample
    objectName: "readerTheme"+modelData.key
    text: modelData.label
    padding: 0
    Accessible.checkable: true
    Accessible.checked: highlighted
    background: Rectangle {
        radius: 5
        color: swatch.sample
        border.color: swatch.highlighted || swatch.hovered
                    ? swatch.modelData.accent : swatch.modelData.rule
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: 4
            color: swatch.modelData.accent
            opacity: swatch.down ? 0.22 : swatch.hovered ? 0.09 : 0
        }
    }
    contentItem: Text {
        text: swatch.text
        font: swatch.font
        color: swatch.modelData.accent
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        Text {
            visible: swatch.highlighted
            anchors.verticalCenter: parent.verticalCenter
            x: 5
            text: "✓"
            font { pixelSize: 13; bold: true }
            color: parent.color
        }
    }
}
