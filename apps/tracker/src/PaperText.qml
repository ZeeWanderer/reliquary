pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

TextArea {
    id: pen
    property int ruledLines: 0
    readonly property real leading: Math.max(1,contentHeight/Math.max(1,lineCount))
    font.family: "Liberation Serif"; font.pixelSize: 18
    color: "#244f67"; placeholderTextColor: "#8d7959"
    textFormat: TextEdit.PlainText
    wrapMode: TextEdit.Wrap
    selectByMouse: true
    activeFocusOnTab: true
    padding: 0
    height: Math.ceil(Math.max(implicitHeight,ruledLines * leading))
    background: Item {
        Repeater {
            model: pen.ruledLines ? Math.max(pen.ruledLines,pen.lineCount) : 0
            Rectangle {
                required property int index
                y: Math.round((index+1)*pen.leading)-1; width: pen.width
                height: 1; color: "#64779199"
            }
        }
    }
    Keys.onTabPressed: nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason)
    Keys.onBacktabPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
}
