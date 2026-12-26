pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic
import QtQuick.Layouts

Dialog {
    id: sheet
    readonly property var marksFinish: parent?.Window.window?.marksFinish ?? Materials.builtin("classic").marks
    readonly property var paperFinish: parent?.Window.window?.paperFinish ?? Materials.builtin("classic").paper
    property Component emblem
    property bool locked: false
    // A scrollable sheet includes the protruding tab in its input bounds.
    property int tabSpace: 0
    readonly property int endMargin: 26 + tabSpace
    parent: Overlay.overlay
    anchors.centerIn: parent
    popupType: Popup.Item
    modal: true
    focus: true
    closePolicy: locked ? Popup.NoAutoClose : Popup.CloseOnEscape
    padding: 22
    leftPadding: 38
    rightPadding: tabSpace ? 0 : endMargin
    rightInset: tabSpace
    spacing: 0
    Overlay.modal: Rectangle { color: "#740d1916" }
    background: Item {
        Rectangle {
            anchors.fill: parent; anchors.topMargin: 7; anchors.bottomMargin: -9
            anchors.leftMargin: 2; anchors.rightMargin: -4
            color: "#660e160f"; radius: 6
        }
        Rectangle {
            anchors.fill: parent; anchors.topMargin: 4; anchors.bottomMargin: -5
            anchors.leftMargin: 2; anchors.rightMargin: -2
            color: sheet.paperFinish.sheetEdge; border.color: "#5f482b"; radius: 5
        }
        Rectangle {
            anchors.fill: parent; anchors.topMargin: 2; anchors.bottomMargin: -3
            color: sheet.paperFinish.underSheet; border.color: "#a88e61"; radius: 5
        }
        Rectangle {
            anchors.fill: parent; radius: 5; color: sheet.paperFinish.sheet; border.color: "#987c4d"
            Image { anchors.fill: parent; anchors.margins: 1; opacity: sheet.paperFinish.grain; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
            Rectangle { x: 19; y: 1; width: 1; height: parent.height-2; color: "#78b7473a" }
            Rectangle { x: 22; y: 1; width: 1; height: parent.height-2; color: "#52b7473a" }
        }
    }
    header: Item {
        implicitHeight: 76
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: sheet.leftPadding
            anchors.rightMargin: sheet.endMargin-8; spacing: 12
            Loader { sourceComponent: sheet.emblem; visible: !!sourceComponent }
            Ink {
                Layout.fillWidth: true; serif: true; font.bold: true; font.pixelSize: 29
                text: sheet.title
            }
            PaperAction { enabled: !sheet.locked; text: "×"; hint: "Close   Esc"; treatment: PaperAction.Label; size: 24; onClicked: sheet.reject() }
        }
        Rectangle { x: 1; y: parent.height-5; height: 2; width: parent.width-sheet.tabSpace-2; color: sheet.marksFinish.rule }
        Rectangle { x: 1; y: parent.height-1; height: 1; width: parent.width-sheet.tabSpace-2; color: sheet.marksFinish.faint }
    }
    footer: null
}
