pragma ComponentBehavior: Bound
import QtQuick

Column {
    id: layout
    required property var reader
    required property var options
    signal change(var patch)
    spacing: 5
    readonly property real half: (width-5)/2
    readonly property real third: (width-10)/3
    component Choice: DocumentChoice {
        scheme: layout.reader.scheme
        width: layout.third
    }
    Row {
        spacing: 5
        Choice {
            objectName: "fitPage"
            width: layout.half
            text: "Fit page"
            picked: !layout.options.fitWidth
            onClicked: layout.change({fitWidth:false})
        }
        Choice {
            objectName: "fitWidth"
            width: layout.half
            text: "Fit width"
            picked: !!layout.options.fitWidth
            onClicked: layout.change({fitWidth:true})
        }
    }
    Row {
        spacing: 5
        Repeater {
            model: ["Auto","One page","Two pages"]
            Choice {
                required property int index
                required property string modelData
                objectName: "readerColumns"+index
                text: modelData
                picked: layout.options.columns === index
                onClicked: layout.change({columns:index})
            }
        }
    }
    Row {
        spacing: 5
        Choice {
            objectName: "continuousPages"
            width: layout.half
            text: "Continuous"
            picked: !!layout.options.continuous
            onClicked: layout.change({continuous: !picked})
        }
        Choice {
            objectName: "coverAlone"
            width: layout.half
            text: "Separate cover"
            enabled: layout.options.columns !== 1
            picked: !!layout.options.cover && enabled
            onClicked: layout.change({cover: !picked})
        }
    }
    Row {
        spacing: 5
        Choice {
            width: layout.half
            text: "Left to right"
            picked: !layout.options.rtl
            onClicked: layout.change({rtl:false})
        }
        Choice {
            objectName: "readRtl"
            width: layout.half
            text: "Right to left"
            picked: !!layout.options.rtl
            onClicked: layout.change({rtl:true})
        }
    }
    Row {
        spacing: 5
        enabled: !!layout.options.continuous
        opacity: enabled ? 1 : 0.55
        Choice {
            text: "−"
            width: 32
            Accessible.name: "Reduce page gap"
            enabled: layout.options.gap > 0
            onClicked: layout.change({gap:Math.max(0,layout.options.gap-2)})
        }
        Choice {
            text: "Gap  "+(layout.options.gap ?? 12)+" px"
            width: layout.width-2*32-3*5-layout.third
            Accessible.name: "Restore 12 pixel page gap"
            onClicked: layout.change({gap:12})
        }
        Choice {
            text: "+"
            width: 32
            Accessible.name: "Increase page gap"
            enabled: layout.options.gap < 50
            onClicked: layout.change({gap:Math.min(50,layout.options.gap+2)})
        }
        Choice {
            objectName: "noPageGap"
            text: "No gap"
            picked: layout.options.gap === 0
            onClicked: layout.change({gap:picked ? 12 : 0})
        }
    }
    PopoverButton {
        objectName: "longStrip"
        height: 29
        width: layout.width
        night: layout.reader.scheme.dark
        font.pixelSize: 13
        text: "Long strip  ·  fit width without gaps"
        onClicked: layout.change({columns:1,fitWidth:true,zoom:100,gap:0,continuous:true})
    }
}
