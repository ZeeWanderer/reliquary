pragma ComponentBehavior: Bound
import QtQuick

Window {
    id: settings
    objectName: "documentSettingsWindow"
    required property var reader
    required property ReaderThemes themes
    readonly property var scheme: themes.current
    transientParent: reader
    flags: Qt.Window | Qt.FramelessWindowHint
    title: "Document settings"
    color: "transparent"
    width: 400
    readonly property int panelHeight: casing.rail + body.implicitHeight + 32 + casing.foot
    height: panelHeight
    minimumWidth: 400
    maximumWidth: 400
    minimumHeight: panelHeight
    maximumHeight: panelHeight
    Shortcut { enabled: settings.contentItem.activeFocus; sequences: ["Escape","Ctrl+W"]; onActivated: settings.close() }

    DocumentFrame {
        id: casing
        scheme: settings.scheme
        field: settings.scheme.stock
    }
    Item {
        width: parent.width
        height: casing.rail
        MouseArea { anchors.fill: parent; onPressed: settings.startSystemMove() }
        Text {
            anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter }
            text: settings.title
            color: settings.scheme.accent
            font { bold: true; pixelSize: 16 }
        }
        PopoverButton {
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            width: 30
            height: 28
            text: "×"
            Accessible.name: "Close settings"
            night: settings.scheme.dark
            onClicked: settings.close()
        }
    }
    function apply(patch) {
        reader.document.setDefaults(tab === 2,patch)
        options = reader.document.defaults(tab === 2)
    }
    property int tab: 0
    property var options: reader.document.defaults(false)
    onTabChanged: if (tab) options = reader.document.defaults(tab === 2)
    component Heading: Text {
        color: settings.scheme.accent
        font { bold: true; pixelSize: 14 }
    }
    Column {
        id: body
        x: casing.inset+16
        y: casing.rail+16
        width: parent.width-2*x
        spacing: 10
        readonly property real cellWidth: (width-12)/3
        Row {
            spacing: 6
            Repeater {
                model: ["Appearance","PDF","Comics"]
                DocumentChoice {
                    scheme: settings.scheme
                    required property int index
                    required property string modelData
                    objectName: "settingsTab"+index
                    text: modelData
                    font.pixelSize: 14
                    night: settings.scheme.dark
                    width: body.cellWidth
                    height: 32
                    picked: settings.tab === index
                    focusPolicy: Qt.StrongFocus
                    onClicked: settings.tab = index
                }
            }
        }
        Column {
            visible: settings.tab !== 0
            width: body.width
            spacing: 9
            Heading { text: settings.tab === 1 ? "PDF defaults" : "Comic defaults" }
            DocumentLayout {
                width: body.width
                reader: settings.reader
                options: settings.options
                onChange: patch => settings.apply(patch)
            }
            Text {
                text: "Individual document choices take precedence."
                font.pixelSize: 13
                color: settings.scheme.accent
            }
            PopoverButton {
                width: body.width
                height: 32
                text: "Restore defaults"
                night: settings.scheme.dark
                onClicked: settings.apply({})
            }
        }
        Column {
            visible: !settings.tab
            width: body.width
            spacing: 10
            Heading { text: "Surround and controls" }
            PopoverButton {
                objectName: "followBookTheme"
                width: body.width
                height: 35
                night: settings.scheme.dark
                highlighted: settings.reader.theme < 0
                Accessible.checkable: true
                Accessible.checked: highlighted
                focusPolicy: Qt.StrongFocus
                font.pixelSize: 14
                text: (highlighted ? "✓  " : "") + "Match book reader"
                onClicked: settings.reader.theme = -1
            }
            Grid {
                columns: 3
                spacing: 6
                Repeater {
                    model: settings.themes.choices
                    ReaderSwatch {
                        width: body.cellWidth
                        height: 43
                        sample: modelData.surround
                        focusPolicy: Qt.StrongFocus
                        highlighted: settings.reader.theme === modelData.key
                        onClicked: settings.reader.theme = modelData.key
                    }
                }
            }
            Item { width: parent.width; height: 1 }
            Heading { text: "Thumbnail size" }
            Row {
                spacing: 6
                Repeater {
                    model: ["Small","Medium","Large"]
                    PopoverButton {
                        required property int index
                        required property string modelData
                        objectName: "previewSize"+index
                        width: body.cellWidth
                        height: 35
                        night: settings.scheme.dark
                        font.pixelSize: 14
                        focusPolicy: Qt.StrongFocus
                        highlighted: settings.reader.previewSize === index
                        Accessible.checkable: true
                        Accessible.checked: highlighted
                        text: (highlighted ? "✓  " : "") + modelData
                        onClicked: settings.reader.previewSize = index
                    }
                }
            }
        }
    }
}
