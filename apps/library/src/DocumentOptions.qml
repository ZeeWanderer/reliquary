pragma ComponentBehavior: Bound
import QtQuick

Column {
    id: panel
    required property var reader
    readonly property var view: reader.view
    property bool tools: false
    readonly property real half: (width-5)/2
    readonly property real third: (width-10)/3
    enabled: reader.canZoom
    spacing: 5
    component Key: PopoverButton {
        night: panel.reader.scheme.dark
        width: panel.half
        height: 29
        focusPolicy: Qt.StrongFocus
        font.pixelSize: 13
    }
    component Choice: DocumentChoice {
        scheme: panel.reader.scheme
        width: panel.half
    }
    Row {
        spacing: 5
        Choice { text: "Layout"; picked: !panel.tools; onClicked: panel.tools = false }
        Choice { objectName: "pageTools"; text: "Tools"; picked: panel.tools; onClicked: panel.tools = true }
    }
    Row {
        visible: !panel.tools
        spacing: 5
        Key {
            width: panel.third
            text: "−"
            Accessible.name: "Zoom out"
            enabled: panel.view.zoom > 100
            onClicked: panel.reader.zoomBy(-1)
        }
        Key {
            width: panel.third
            text: (panel.view.zoom || 100)+"%"
            Accessible.name: "Reset zoom"
            onClicked: panel.reader.changeView({zoom:100})
        }
        Key {
            objectName: "zoomIn"
            width: panel.third
            text: "+"
            Accessible.name: "Zoom in"
            enabled: panel.view.zoom < 400
            onClicked: panel.reader.zoomBy(1)
        }
    }
    DocumentLayout {
        visible: !panel.tools
        width: parent.width
        reader: panel.reader
        options: panel.view
        onChange: patch => panel.reader.changeView(patch)
    }
    Column {
        visible: panel.tools
        width: parent.width
        spacing: 5
        Row {
            spacing: 5
            Key {
                text: "Turn left"
                onClicked: panel.reader.changeView({rotation:(panel.view.rotation+3)%4})
            }
            Key {
                objectName: "rotateRight"
                text: "Turn right"
                onClicked: panel.reader.changeView({rotation:(panel.view.rotation+1)%4})
            }
        }
        Row {
            spacing: 5
            Key {
                objectName: "trimMargins"
                text: panel.view.trim ? "Show margins" : "Trim margins"
                onClicked: panel.reader.changeView({trim:!panel.view.trim})
            }
            Key {
                objectName: "overview"
                text: "Overview"
                onClicked: panel.reader.toggleOverview()
            }
        }
        Row {
            spacing: 5
            Key {
                text: panel.reader.lens ? "Hide magnifier" : "Magnifier"
                onClicked: panel.reader.toggleTool("lens")
            }
            Key {
                objectName: "selectText"
                visible: panel.reader.pdf
                text: panel.reader.selecting ? "Pan pages" : "Select text"
                onClicked: panel.reader.toggleTool("selecting")
            }
        }
        Text { text: "Page colors"; color: panel.reader.scheme.accent; font.bold: true }
        Row {
            spacing: 5
            Repeater {
                model: ["Original","Invert","Grayscale"]
                Choice {
                    required property int index
                    required property string modelData
                    width: panel.third
                    text: modelData
                    picked: panel.view.tone === index
                    onClicked: panel.reader.changeView({tone:index})
                }
            }
        }
        Key {
            text: "Restore document defaults"
            objectName: "resetDocumentView"
            width: panel.width
            onClicked: panel.reader.document.resetPageView()
        }
    }
}
