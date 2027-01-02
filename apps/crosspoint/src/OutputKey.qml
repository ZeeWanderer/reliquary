pragma ComponentBehavior: Bound
import QtQuick

Cap {
    // Only the operation and its owner matter. A refreshed battery reading
    // keeps the offer. Switching away and back still cancels the press.
    required property string destination
    readonly property string offer: visible && enabled ? destination : ""
    property string armed: ""
    signal triggered()

    onOfferChanged: armed = ""
    onPressed: armed = offer
    onCanceled: armed = ""
    onClicked: {
        if (!armed || armed !== offer)
            return;
        armed = "";
        triggered();
    }
}
