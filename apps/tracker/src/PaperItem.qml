import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic

MenuItem {
    id: entry
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    property string shortcutText: ""
    property string provider: ""
    property string symbol: ""
    property bool marked: false
    readonly property bool hot: highlighted || !!subMenu?.visible
    property color tone: symbol==="archive" ? entry.printingFinish.alert : entry.printingFinish.menuSymbol
    readonly property color pen: hot ? "#fff4cc" : tone
    hoverEnabled: true
    implicitHeight: visible ? (menu?.contextMenu ? 37 : 36) : 0
    leftPadding: menu?.gutter ?? 31; rightPadding: 11
    indicator: null; arrow: null
    opacity: enabled ? 1 : 0.50
    contentItem: Item {
        Ink {
            width: parent.width - (entry.subMenu ? 18 : suffix.width) - 4; height: parent.height
            color: entry.hot ? "#fff6da" : entry.printingFinish.menu; text: entry.text
            font.bold: true; font.pixelSize: 15
        }
        Ink {
            id: suffix; anchors.right: parent.right; height: parent.height
            text: entry.shortcutText; mono: true; font.pixelSize: entry.menu?.contextMenu ? 14 : 12
            color: entry.hot ? "#efdeaa" : entry.printingFinish.secondary
        }
        InkMark {
            symbol: entry.subMenu ? "chevron" : ""; width: 15; ink: entry.pen
            anchors.verticalCenter: parent.verticalCenter; anchors.right: parent.right
        }
        Loader {
            active: !!entry.provider
            x: -26-width/2
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: ProviderStamp { provider: entry.provider; miniature: true }
        }
        InkMark {
            symbol: entry.provider ? "" : entry.marked ? "check" : entry.symbol
            ink: entry.pen
            anchors.verticalCenter: parent.verticalCenter
            x: entry.menu?.contextMenu ? -37 : -25
        }
    }
    background: Item {
        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: entry.provider ? entry.leftPadding-6 : 0
            radius: 3; color: entry.hot ? (entry.down ? "#143731" : "#315d54") : "transparent"
        }
        Rectangle {
            x: entry.leftPadding-1; width: parent.width - x - 6; height: 1
            anchors.bottom: parent.bottom; color: "#45899b99"
        }
    }
}
