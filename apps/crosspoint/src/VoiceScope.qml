pragma ComponentBehavior: Bound
import QtQuick

Well {
    id: scope
    required property var test
    required property string standby
    required property bool original
    required property string message
    required property bool warning
    readonly property bool recorded: test.duration > 0
    base: "#0c1d20"
    Ink {
        x: 19
        y: 17
        stamp: true
        display: true
        text: "Mic test"
    }
    Lamp {
        x: 108
        y: 19
        light: scope.test.recording ? "#ff864d" : scope.test.playing ? "#9cfce3" : "#37524f"
    }
    Ink {
        objectName: "micState"
        x: 125
        y: 14
        display: true
        font.pixelSize: 15
        color: scope.test.recording ? "#ffab74" : "#94eed8"
        text: scope.test.recording ? (scope.recorded ? "RECORDING" : "OPENING")
            : scope.test.playing ? (scope.original ? "ORIGINAL" : "PROCESSED") : scope.standby
    }
    Ink {
        anchors.right: parent.right
        anchors.rightMargin: 20
        y: 14
        display: true
        font.pixelSize: 15
        text: (scope.test.playing ? "−" + (scope.test.duration - scope.test.position).toFixed(1) : scope.test.duration.toFixed(1)) + " s" + (scope.test.recording ? " / 30" : "")
    }
    Item {
        id: scopeTrace
        x: 20
        y: 47
        width: scope.width - 40
        height: scope.height - 47 - 135
        readonly property var bars: scope.test.peaks
        Repeater {
            model: 11
            Rectangle {
                required property int index
                width: 1
                height: scopeTrace.height
                x: Math.round((scopeTrace.width - width) * index / 10)
                color: "#21413e"
            }
        }
        Repeater {
            model: 5
            Rectangle {
                required property int index
                width: scopeTrace.width
                height: 1
                y: Math.round((scopeTrace.height - height) * index / 4)
                color: index === 2 ? "#46726c" : "#21413e"
            }
        }
        Repeater {
            model: scopeTrace.bars.length
            Rectangle {
                required property int index
                readonly property real level: scopeTrace.bars[index] ?? 0
                readonly property real step: scopeTrace.width / scopeTrace.bars.length
                width: Math.max(1, Math.round((index + 1) * step) - x - 1)
                height: Math.max(2, Math.round(Math.sqrt(level) * scopeTrace.height))
                x: Math.round(index * step)
                y: Math.round((scopeTrace.height - height) / 2)
                color: level >= 1 ? "#ff995b" : "#8ee7ca"
            }
        }
        Rectangle {
            visible: scope.test.playing
            x: Math.round((parent.width - width) * scope.test.position / (scope.test.duration || 1))
            width: 2
            height: parent.height
            color: "#fff3b8"
        }
    }
    Column {
        y: scope.height - 123
        x: 20
        spacing: 5
        Repeater {
            model: ["IN", "OUT"]
            Item {
                id: meter
                required property int index
                required property string modelData
                readonly property int db: index === 0 ? scope.test.input : scope.test.output
                height: 20
                width: scope.width - 40
                Ink {
                    text: meter.modelData
                    height: parent.height
                    display: true
                    font.pixelSize: 13
                }
                Row {
                    x: 38
                    spacing: 2
                    anchors.verticalCenter: parent.verticalCenter
                    Repeater {
                        model: 40
                        Rectangle {
                            required property int index
                            width: (meter.width - 112 - 78) / 40
                            height: 11
                            color: meter.db <= index * 2 - 80 ? "#25413f" : index >= 37 ? "#ff9660" : "#94efd5"
                        }
                    }
                }
                Ink {
                    anchors.right: parent.right
                    text: meter.db > -80 ? meter.db + " dB" : "— dB"
                    font.pixelSize: 13
                    display: true
                    height: parent.height
                }
            }
        }
    }
    Ink {
        objectName: "micStatus"
        x: 20
        y: scope.height - 69
        width: scope.width - 40
        height: 53
        color: scope.warning ? "#ffb188" : "#a6c9c3"
        wrapMode: Text.WordWrap
        maximumLineCount: 3
        font.pixelSize: 14
        text: scope.message
        Help { text: scope.message }
    }
}
