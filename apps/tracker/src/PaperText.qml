pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials
import QtQuick.Controls.Basic

TextArea {
    id: pen
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    property int ruledLines: 0
    readonly property real leading: Math.max(1,contentHeight/Math.max(1,lineCount))
    font.family: "Liberation Serif"; font.pixelSize: 18
    color: pen.printingFinish.notes; placeholderTextColor: pen.printingFinish.placeholder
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
                height: 1; color: pen.printingFinish.ruling
            }
        }
    }
    Keys.onTabPressed: nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason)
    Keys.onBacktabPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
}
