pragma ComponentBehavior: Bound
import QtQuick

Key {
    required property int centerY
    y: centerY-20
    width: text ? 138 : faceHeight
    faceHeight: 38
    corners: faceHeight/2
    recessed: true
    glyphSize: text ? 18 : 23
    face: "#62626e"
}
