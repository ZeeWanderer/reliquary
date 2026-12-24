pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: book
    required property var entries
    readonly property int preferredHeight: 440
    spacing: 10
    function begin() { query.forceActiveFocus() }
    function scrollBy(amount) {
        list.contentY=Math.max(list.originY,Math.min(list.originY+list.contentHeight-list.height,list.contentY+amount))
    }
    Field {
        id: query
        objectName: "shortcutSearch"
        Layout.fillWidth: true; Layout.preferredHeight: 33
        placeholderText: "Find a command, shortcut or group"
        Keys.onUpPressed: book.scrollBy(-34)
        Keys.onDownPressed: book.scrollBy(34)
        Keys.onPressed: event=>{
            if (event.key===Qt.Key_PageUp) book.scrollBy(-list.height)
            else if (event.key===Qt.Key_PageDown) book.scrollBy(list.height)
            else return
            event.accepted=true
        }
    }
    Rectangle {
        Layout.fillWidth: true; Layout.fillHeight: true
        color: "#101517"; radius: 4; border.color: "#0a0c0f"
        ListView {
            id: list
            objectName: "shortcutRows"
            anchors.fill: parent; anchors.margins: 3; clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: {
                const text=query.text.trim().toLowerCase()
                if (!text) return book.entries
                const exact=book.entries.filter(row=>row[2].toLowerCase()===text)
                if (exact.length) return exact
                const terms=text.split(/\s+/)
                return book.entries.filter(row=>terms.every(t=>row.join(" ").toLowerCase().includes(t)))
            }
            onModelChanged: positionViewAtBeginning()
            delegate: Column {
                id: row
                required property int index
                required property var modelData
                width: rail.rowWidth
                Label {
                    visible: row.index===0 || list.model[row.index-1]?.[0]!==row.modelData[0]
                    width: parent.width; height: 32; leftPadding: 12
                    text: row.modelData[0].toUpperCase()
                    color: "#ffb755"; font.pixelSize: 12; font.weight: Font.Black; font.letterSpacing: 0.8
                }
                Rectangle {
                    height: 34; width: parent.width
                    color: row.index%2 ? "#21272b" : "#1a2024"
                    Label {
                        anchors.left: parent.left; anchors.right: cap.left; height: parent.height
                        leftPadding: 12; rightPadding: 8; text: row.modelData[1]
                    }
                    Rectangle {
                        id: cap
                        anchors.right: parent.right; anchors.rightMargin: 10; y: 5
                        height: 24; width: shortcut.implicitWidth+18
                        radius: 4; color: "#363c44"; border.color: "#51565f"
                        Label {
                            id: shortcut
                            anchors.centerIn: parent; mono: true; font.pixelSize: 12
                            text: row.modelData[2]; color: "#f0f1f3"
                        }
                    }
                }
            }
        }
        Rail { id: rail; view: list }
        Label { anchors.centerIn: parent; visible: !list.count; text: "No matching shortcuts"; color: "#aab6c2" }
    }
}
