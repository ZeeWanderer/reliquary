pragma ComponentBehavior: Bound
import QtQuick

Key {
    required property int centerY
    y: centerY-20
    width: text ? 138 : height
    height: 38
    corners: height/2
    recessed: true
    glyphSize: text ? 18 : 23
    face: "#62626e"
}
