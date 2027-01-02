import QtQuick

// G502 X LIGHTSPEED stage legend. Position in the sorted list determines
// the colour, independently of the selected speed and the Shift target.
Lamp {
    required property int stage
    readonly property string description: ["", "White", "Orange", "Teal", "Yellow", "Purple"][stage]
    width: 12
    light: ["#30373b", "#ffffff", "#ff6400", "#28ffdc", "#ffff14", "#dc14ff"][stage]
}
