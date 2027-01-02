pragma ComponentBehavior: Bound
import QtQuick

Rectangle {
    id: shell
    radius: 17
    color: "#090c0e"
    border.color: "#090b0c"
    Rectangle {
        x: 1
        y: 1
        width: parent.width - 2
        height: parent.height - 3
        radius: Math.max(0, shell.radius - 1)
        gradient: Gradient {
            GradientStop {
                position: 0
                color: "#7f898f"
            }
            GradientStop {
                position: .04
                color: "#394147"
            }
            GradientStop {
                position: .9
                color: "#22262b"
            }
            GradientStop {
                position: 1
                color: "#111419"
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 3
        anchors.bottomMargin: 7
        radius: Math.max(0, shell.radius - 3)
        gradient: Gradient {
            GradientStop {
                position: 0
                color: "#60686d"
            }
            GradientStop {
                position: .006
                color: "#434b51"
            }
            GradientStop {
                position: .2
                color: "#333b42"
            }
            GradientStop {
                position: .95
                color: "#293036"
            }
            GradientStop {
                position: .994
                color: "#242a2f"
            }
            GradientStop {
                position: 1
                color: "#171c21"
            }
        }
        border.color: "#35404a"
        Image {
            anchors.fill: parent
            anchors.margins: 4
            source: "image://finish/metal"
            fillMode: Image.Tile
            opacity: .115
        }
    }
    Repeater {
        model: 4
        delegate: Rectangle {
            id: screw
            required property int index
            x: index % 2 ? shell.width - 34 : 16
            y: index < 2 ? 22 : shell.height - 45
            width: 18
            height: 18
            radius: 9
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: "#090d11"
                }
                GradientStop {
                    position: 1
                    color: "#677077"
                }
            }
            Rectangle {
                anchors.centerIn: parent
                width: 14
                height: 14
                radius: 7
                border.color: "#12161a"
                gradient: Gradient {
                    GradientStop {
                        position: 0
                        color: "#80888c"
                    }
                    GradientStop {
                        position: .32
                        color: "#454c51"
                    }
                    GradientStop {
                        position: 1
                        color: "#20252b"
                    }
                }
                Item {
                    anchors.centerIn: parent
                    rotation: 28 + screw.index * 71
                    Repeater {
                        model: 2
                        delegate: Rectangle {
                            required property int index
                            width: 9
                            height: 2
                            radius: 1
                            rotation: index * 90
                            anchors.centerIn: parent
                            color: "#101419"
                        }
                    }
                }
            }
        }
    }
}
