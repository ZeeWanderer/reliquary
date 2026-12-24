pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls

Controls.ToolTip {
    id: hint
    required property var frame
    property Item owner
    function offer(request) {
        if (owner===request) return
        owner=request
        delayTimer.restart()
    }
    Timer { id: delayTimer; interval: 470 }
    HoverHandler { id: pointer; parent: hint.frame.contentItem; blocking: false }
    readonly property Item target: owner?.parent ?? null
    readonly property point corner: target ? target.mapToItem(frame.contentItem,0,0) : Qt.point(0,0)
    readonly property point at: target ? pointer.point.scenePosition : Qt.point(0,0)
    readonly property bool pointing: !!target && pointer.hovered && at.x>=corner.x && at.x<=corner.x+target.width &&
                                     at.y>=corner.y && at.y<=corner.y+target.height
    readonly property string detail: owner?.detail ?? ""
    parent: frame.contentItem
    visible: !!target && !delayTimer.running && frame.visible && !frame.menuVisible
    closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutside
    margins: 8; padding: 10; horizontalPadding: 13
    text: owner?.text ?? ""
    FontMetrics { id: titleSize; font: caption.font }
    FontMetrics { id: detailSize; font: explanation.font }
    readonly property real requested: Math.max(titleSize.advanceWidth(text),
        ...detail.split("\n").map(s=>detailSize.advanceWidth(s)))+2*horizontalPadding+4
    width: Math.ceil(Math.min(436,requested,frame.width/2-32))
    x: {
        if (!target) return 0
        const right=at.x+21
        if (pointing) return Math.round(right+width+margins<=frame.width ? right : at.x-21-width)
        return Math.round(Math.max(margins,Math.min(frame.width-width-margins,corner.x+(target.width-width)/2)))
    }
    y: {
        if (!target) return 0
        const top=pointing ? Math.max(at.y-32,corner.y) : corner.y
        const bottom=pointing ? Math.min(at.y+32,corner.y+target.height) : corner.y+target.height
        const below=bottom+7
        return Math.round(below+height+margins<=frame.height ? below : Math.max(margins,top-height-7))
    }
    background: Item {
        Rectangle { x: 1; y: 3; width: parent.width; height: parent.height; radius: 5; color: "#65000000" }
        Rectangle {
            objectName: "hintPlate"
            anchors.fill: parent; radius: 5; color: "#20252b"; border.color: "#0b0e11"
            Rectangle { anchors.fill: parent; anchors.margins: 1; radius: 4; color: "transparent"; border.color: "#62666d" }
            Rectangle { x: 5; y: 7; width: 2; height: parent.height-14; radius: 1; color: "#c5904b" }
        }
    }
    contentItem: Column {
        spacing: 4
        Label {
            id: caption
            width: parent.width; text: hint.text; color: "#ffce86"
            font.weight: Font.Bold; font.pixelSize: 13
            wrapMode: Text.Wrap; maximumLineCount: 3
        }
        Label {
            id: explanation
            width: parent.width; visible: !!text; text: hint.detail
            color: "#d5dde4"; font.pixelSize: 12
            wrapMode: Text.Wrap; maximumLineCount: 6
        }
    }
}
