pragma ComponentBehavior: Bound
import QtQuick

// One line of instrument data. The case owns the aperture dimensions.
Readout {
    id: meter
    required property string text
    property string labelName: ""
    property int pixelSize: 11
    property int inset: 3
    implicitWidth: 42; implicitHeight: 21
    illuminated: text.length>0
    Accessible.role: Accessible.StaticText
    Accessible.name: text
    Label {
        objectName: meter.labelName
        anchors.fill: parent; anchors.leftMargin: meter.inset; anchors.rightMargin: meter.inset
        horizontalAlignment: Text.AlignHCenter
        text: meter.text; color: meter.ink
        mono: true; font.pixelSize: meter.pixelSize; font.weight: Font.DemiBold
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8
    }
}
