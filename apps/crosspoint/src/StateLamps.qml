pragma ComponentBehavior: Bound
import QtQuick

Row {
    id: pair
    required property int marks
    property string activityHint: ""
    property string customHint: ""
    property int side: 6
    spacing: 2
    readonly property string description: "Left · " + (activityHint || (marks & 1 ? "active on device" : "no confirmed activity")) +
        "\nRight · " + (customHint || (marks & 2 ? "customized in this profile" : "no local changes"))
    Lamp {
        objectName: "activityLamp"
        width: pair.side
        lit: (pair.marks & 1) !== 0
        light: "#6ff4ce"
    }
    Lamp {
        objectName: "customLamp"
        width: pair.side
        lit: (pair.marks & 2) !== 0
        light: "#ffae56"
    }
    component Lamp: Rectangle {
        required property bool lit
        required property color light
        height: width
        radius: 1
        color: lit ? light : "#262e34"
        border.color: "#151b1f"
        Rectangle {
            x: 1
            y: 1
            width: parent.width - 2
            height: 1
            color: parent.lit ? "#98ffffff" : "#88000000"
        }
    }
}
