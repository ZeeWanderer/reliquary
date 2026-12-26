pragma ComponentBehavior: Bound
import QtQuick

ActionKey {
    id: key
    required property var ui
    required property var card
    required property int rowIndex
    property bool repeat: false
    readonly property bool movie: card.kind === "movie"
    readonly property bool forward: repeat ? !!card.canRepeatStep : !!card.canStep
    readonly property bool backward: repeat ? !!card.canRepeatRetreat : !!card.canRetreat
    property string pressedId
    text: movie ? (dark ? "✓ Watched" : "✓") : (dark ? "+ 1" : "+")
    hint: movie ? "Mark watched" : !backward ? "Advance progress" :
        (forward ? "Advance progress · " : "") + "Right-click to step back"
    enabled: rowIndex >= 0 && !card.archived && !ui.drawer.busy && !ui.protects(card.id) && (forward || backward)
    opacity: enabled && forward ? 1 : 0.45
    onPressed: pressedId = card.id
    function step(back) {
        if (pressedId === card.id && ui.acceptAction(key,card.id))
            ui.drawer.step(rowIndex,repeat,back)
    }
    onClicked: if (forward) step(false)
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        enabled: !key.movie
        onPressed: key.pressedId = key.card.id
        onClicked: if (key.backward) key.step(true)
    }
}
