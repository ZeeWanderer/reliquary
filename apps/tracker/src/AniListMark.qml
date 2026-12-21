import QtQuick

Rectangle {
    id: badge
    implicitWidth: 34; implicitHeight: 25; radius: 4
    color: "#203e56"; border.color: "#34362e"; rotation: -1
    Row {
        anchors.centerIn: parent; spacing: -1
        Ink { text: "A"; font.bold: true; font.pixelSize: Math.round(badge.height*0.76); color: "#fff5d6" }
        Ink { text: "L"; font.bold: true; font.pixelSize: Math.round(badge.height*0.76); color: "#76c6d8" }
    }
    Image { anchors.fill: parent; anchors.margins: 1; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
}
