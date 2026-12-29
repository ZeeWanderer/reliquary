pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Multitap.Panel

ComboBox {
    id: mode
    property bool openAbove: false
    property int faceHeight: 34
    implicitHeight: faceHeight+bottomInset
    bottomInset: Faceplate.KeyDrop
    bottomPadding: topPadding+bottomInset
    leftPadding: 11; rightPadding: 22
    indicator: Glyph {
        x: mode.width-25; y: 7+cap.travel; width: 16; symbol: "down"
        rotation: mode.popup.visible!==mode.openAbove ? 180 : 0
    }
    contentItem: Legend {
        text: mode.displayText; color: "#edecf7"; font.bold: true; font.pixelSize: 14
        verticalAlignment: Text.AlignVCenter; topPadding: 2*cap.travel
    }
    background: KeyCap { id: cap; control: mode; down: mode.down }
    delegate: ItemDelegate {
        id: option
        required property int index
        required property string modelData
        objectName: mode.objectName+"Option"+index
        width: mode.popup.availableWidth; height: 34
        text: modelData
        highlighted: mode.highlightedIndex===index
        readonly property bool selected: mode.currentIndex===index
        contentItem: Legend {
            text: option.text; leftPadding: 20; verticalAlignment: Text.AlignVCenter
            color: option.selected?"#decaff":"#f1eff9"; font.pixelSize: 14; font.bold: true
            Rectangle {
                x: 4; anchors.verticalCenter: parent.verticalCenter
                width: 8; height: 8; radius: 4
                color: option.selected?"#c2a4ff":"#1b1b21"
                border.color: option.selected?"#e0ceff":"#61616d"
            }
        }
        background: Rectangle {
            radius: 6
            color: option.down?"#363145":option.highlighted?"#54496d":"#30313c"
            border.color: option.highlighted?"#a18ccb":"#3d3e49"
        }
    }
    popup: Popup {
        y: mode.openAbove ? -height-7 : mode.height-mode.bottomInset+7; width: mode.width
        padding: 5; implicitHeight: menuList.contentHeight+2*padding
        contentItem: ListView {
            id: menuList
            model: mode.popup.visible ? mode.delegateModel : null
            currentIndex: mode.highlightedIndex
            clip: true; interactive: false; spacing: 2
        }
        background: PopupPanel { face: "#1d1d26" }
    }
}
