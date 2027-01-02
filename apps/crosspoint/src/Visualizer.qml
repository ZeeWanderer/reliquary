pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: panel
    required property Session session
    property int tab: 0
    readonly property var values: session.edits
    readonly property int gap: Math.max(4, Math.min(13, (height - 165) / 4))
    readonly property var modes: ["fixed", "reactive", "gradient"]

    Row {
        spacing: 4
        Repeater {
            model: ["Bars", "Gain", "EQ", "Peak"]
            NavigationKey {
                required property string modelData
                required property int index
                objectName: "visualTab" + index
                marks: panel.session.marks("patterns/audio/" + modelData.toLowerCase())
                width: Math.floor((panel.width - 12) / 4)
                height: 34
                size: 12
                latched: panel.tab === index
                text: modelData
                hint: ["Bar colors, smooth animation and intensity.", "Automatic or manual sensitivity.",
                       "Filter low and high frequencies.", "Highlight peaks above a threshold."][index]
                onClicked: panel.tab = index
            }
        }
    }
    component Toggle: Row {
        required property string field
        required property string label
        required property string help
        spacing: 5
        NavigationKey {
            objectName: parent.field
            marks: panel.session.settingMarks(parent.field)
            width: panel.width - 79
            height: 34
            text: parent.label + (latched ? "  ✓" : "")
            size: 13
            hint: parent.help
            latched: !!panel.values[parent.field]
            onClicked: panel.session.change(parent.field, !latched)
        }
        SettingSource { height: 34; session: panel.session; setting: parent.field }
    }
    component Range: Item {
        id: range
        required property string field
        required property string label
        required property string help
        property bool available: true
        width: panel.width
        height: 64
        Ink {
            height: 26
            width: parent.width - 123
            text: range.label
            font.pixelSize: 13
            color: range.available ? "#f4efe2" : "#959da1"
            Help { text: range.help }
        }
        Ink {
            id: parameterValue
            anchors.right: source.left
            anchors.rightMargin: 6
            height: 26
            text: range.available ? Math.round(slide.preview) + "%" : "—"
            font.pixelSize: 13
            display: true
        }
        SettingSource { id: source; session: panel.session; setting: range.field; anchors.right: parent.right }
        Fader {
            id: slide
            valueLabel: parameterValue
            objectName: range.field
            y: 29
            height: 35
            width: parent.width
            destination: panel.session.settingDestination(range.field)
            acceptedValue: panel.values[range.field]
            enabled: range.available
            opacity: enabled ? 1 : .42
            Accessible.name: range.help
            onCommit: level => panel.session.change(range.field, Math.round(level))
        }
    }
    Column {
        y: 34 + panel.gap
        spacing: panel.gap
        visible: panel.tab === 0
        Row {
            spacing: 5
            Choice {
                objectName: "vizMode"
                destination: panel.session.settingDestination("vizMode")
                branchMarks: panel.modes.map(mode => panel.session.marks("patterns/audio/bars/" + mode))
                width: panel.width - 79
                height: 34
                labels: ["Fixed", "Reactive", "Gradient"]
                current: panel.modes.indexOf(panel.values.vizMode)
                hint: "Use one bar color, blend Low to High with volume, or spread a spectrum across the keyboard."
                onChosen: index => panel.session.change("vizMode", panel.modes[index])
            }
            SettingSource { height: 34; session: panel.session; setting: "vizMode" }
        }
        Toggle { field: "vizSmooth"; label: "Smooth"; help: "Soften movement and light partial bar edges." }
        Range { field: "vizBoost"; label: "Intensity"; help: "Boost the height of every bar." }
    }
    Column {
        y: 34 + panel.gap
        spacing: panel.gap
        visible: panel.tab === 1
        Toggle { field: "vizAuto"; label: "Auto gain"; help: "Adjust sensitivity automatically as volume changes." }
        Range {
            field: "vizManual"
            label: "Manual"
            available: !panel.values.vizAuto
            help: "Turn off Auto gain to set manual sensitivity. Lower values pick up quieter sounds."
        }
        Ink {
            width: panel.width
            height: 38
            wrapMode: Text.WordWrap
            font.pixelSize: 13
            text: panel.values.vizAuto ? "Sensitivity follows the volume of each band." : "Set a lower value for quieter sounds."
        }
    }
    Column {
        y: 34 + panel.gap
        spacing: panel.gap
        visible: panel.tab === 2
        Range { field: "vizBass"; label: "Bass"; help: "Filter quiet sounds up to 600 Hz. At 100% these bars stay dark." }
        Range { field: "vizTreble"; label: "Treble"; help: "Filter quiet sounds above 600 Hz. At 100% these bars stay dark." }
    }
    Column {
        y: 34 + panel.gap
        spacing: panel.gap
        visible: panel.tab === 3
        Toggle { field: "vizPeaks"; label: "Highlight"; help: "Use the Peak color for lit keys above the threshold." }
        Range { field: "vizThreshold"; label: "Threshold"; available: panel.values.vizPeaks; help: "Height at which each bar switches to the Peak color." }
        Ink {
            width: panel.width
            height: 38
            wrapMode: Text.WordWrap
            font.pixelSize: 13
            text: panel.values.vizPeaks ? "Use Peak below to choose the highlight color." : "Turn on Highlight to mark loud sounds."
        }
    }
}
