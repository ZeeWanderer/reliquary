pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls
import QtQuick.Layouts

FocusScope {
    id: picker
    required property var entries
    required property string prompt
    property alias fieldName: query.objectName
    property string currentValue: ""
    property string emptyText: "No entries"
    property bool searchable: entries.length>6
    property int rowHeight: 36
    property int maximumRows: 9
    property int elide: Text.ElideRight
    signal chosen(var entry)

    // Reserve the original size during filtering, keeping the pointer and field still.
    implicitHeight: tray.y+10+(entries.length ? Math.min(maximumRows,entries.length)*rowHeight : 58)
    function begin() {
        query.clear()
        rows.positionViewAtBeginning()
        const current=entries.findIndex(e=>!e.disabled && e.value===currentValue)
        move(1,current<0 ? -1 : current-1)
        if (searchable) query.forceActiveFocus()
        else rows.forceActiveFocus(Qt.TabFocusReason)
    }
    function move(by,from=rows.currentIndex) {
        for (let i=from+by;i>=0 && i<rows.count;i+=by) {
            if (rows.model[i].disabled) continue
            rows.currentIndex=i
            rows.positionViewAtIndex(i,ListView.Contain)
            return
        }
        if (from<0) rows.currentIndex=-1
    }
    function accept() {
        const entry=rows.model[rows.currentIndex]
        if (entry && !entry.disabled) chosen(entry)
    }
    Keys.onDownPressed: move(1)
    Keys.onUpPressed: move(-1)
    Keys.onEnterPressed: accept()
    Keys.onReturnPressed: accept()
    Field {
        id: query
        visible: picker.searchable
        width: parent.width; height: 32
        placeholderText: picker.prompt
        Keys.onDownPressed: picker.move(1)
        Keys.onUpPressed: picker.move(-1)
        onAccepted: picker.accept()
    }
    Rectangle {
        id: tray
        y: picker.searchable ? query.height+9 : 0
        width: parent.width; height: Math.max(0,parent.height-y)
        color: "#434851"; radius: 6
        Rectangle {
            anchors.fill: parent; anchors.bottomMargin: 1
            radius: 6; color: "#101518"
            border.color: rows.visualFocus ? "#bc915d" : "#090b0d"
            border.width: 1
            Rectangle { x: 4; y: 1; height: 2; width: parent.width-8; color: "#66000000" }
        }
        ListView {
            id: rows
            objectName: "pickerRows"
            anchors.fill: parent; anchors.margins: 5
            clip: true; boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: false
            activeFocusOnTab: !picker.searchable
            model: {
                const term=picker.searchable ? query.text.trim().toLowerCase() : ""
                return term ? picker.entries.filter(e=>(e.label+" "+(e.detail || "")).toLowerCase().includes(term)) : picker.entries
            }
            onModelChanged: { positionViewAtBeginning(); picker.move(1,-1) }
            delegate: Controls.AbstractButton {
                id: choice
                required property var modelData
                required property int index
                readonly property bool current: ListView.isCurrentItem && enabled
                width: choiceRail.rowWidth
                height: picker.rowHeight; padding: 0
                focusPolicy: Qt.NoFocus; enabled: !modelData.disabled
                objectName: modelData.verb ? "pick-"+modelData.verb+"-"+index : ""
                text: modelData.label || ""
                Accessible.description: modelData.detail || ""
                Accessible.role: Accessible.ListItem
                Accessible.selected: current
                background: Item {
                    Rectangle {
                        width: parent.width; height: parent.height-1; radius: 3
                        color: choice.current ? "#383125" : choice.hovered ? "#293138" : "#1b2227"
                        border.color: choice.current ? "#6b5234" : "#20282e"
                        Rectangle {
                            visible: choice.current
                            x: 5; y: 6; height: parent.height-12; width: 3; radius: 1; color: "#ffbb58"
                        }
                    }
                }
                contentItem: RowLayout {
                    Label {
                        id: title
                        Layout.fillWidth: true; Layout.leftMargin: 15
                        text: choice.text; elide: picker.elide
                        color: !choice.enabled ? "#969fa8" : choice.current ? "#ffd08b" : "#e2e7ed"
                    }
                    Label {
                        id: detail
                        Layout.maximumWidth: choice.width*0.46; Layout.rightMargin: 11
                        text: choice.modelData.detail || ""; color: "#aab7c2"; font.pixelSize: 12
                        elide: Text.ElideMiddle
                    }
                }
                Tip { shown: choice.hovered && (title.truncated || detail.truncated); text: choice.text; detail: choice.modelData.detail || "" }
                onClicked: picker.chosen(modelData)
            }
        }
        Label {
            anchors.centerIn: parent; visible: !rows.count; color: "#a4b1bc"
            text: picker.entries.length ? "No matches" : picker.emptyText
        }
        Rail { id: choiceRail; view: rows }
    }
}
