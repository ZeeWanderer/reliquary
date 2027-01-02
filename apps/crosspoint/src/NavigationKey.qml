pragma ComponentBehavior: Bound
import QtQuick

Cap {
    id: key
    // Bit 0 belongs to the live device. Bit 1 belongs to the edited profile.
    // A shared selector with no corresponding feature leaves the strip out.
    property int marks: -1
    property string activityHint: ""
    property string customHint: ""
    readonly property string stateHint: lights.item?.description ?? ""
    Accessible.description: stateHint
    helpText: stateHint ? hint + "\n" + stateHint : hint

    Loader {
        id: lights
        active: key.marks >= 0
        x: key.width - width - 6
        y: key.travel + 3
        sourceComponent: StateLamps {
            marks: key.marks
            activityHint: key.activityHint
            customHint: key.customHint
            side: key.height < 38 ? 5 : 6
        }
    }
}
