pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: panel
    required property var host
    readonly property var survey: host.receiverSurvey
    readonly property bool busy: !!survey.busy
    readonly property var devices: survey.list ?? []

    Well {
        width: parent.width
        height: 263
        Column {
            visible: !panel.devices.length
            width: parent.width - 64
            anchors.centerIn: parent
            spacing: 12
            Ink {
                objectName: "receiverMessage"
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                display: true
                font.pixelSize: 17
                text: panel.host.demo ? "Receiver checks are off in sample mode" :
                      panel.busy ? "Reading LIGHTSPEED receivers…" :
                      panel.survey.error || "No LIGHTSPEED keyboard or mouse receiver found"
            }
            Ink {
                visible: !panel.host.demo && !panel.busy && !panel.survey.error
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                color: "#c6d0d5"
                text: "Plug in your keyboard or mouse receiver, then refresh."
            }
        }
        ListScroll { id: scroll; view: list }
        ListView {
            id: list
            objectName: "receiverList"
            anchors.fill: parent
            anchors.margins: 10
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            interactive: false
            activeFocusOnTab: count > 0
            keyNavigationEnabled: true
            spacing: 12
            model: panel.devices
            delegate: Column {
                id: receiver
                required property int index
                required property var modelData
                readonly property bool firmwareInterface: !!modelData.firmwareInterface
                readonly property int capacity: modelData.capacity ?? 0
                readonly property var records: modelData.records ?? []
                readonly property int confirmed: records.filter(row => row.stored && !row.conflict).length
                readonly property string receiverHint: {
                    if (firmwareInterface)
                        return "The receiver type is unavailable in firmware mode.";
                    if (modelData.role === "mouse")
                        return "Mouse receiver. To share with a keyboard, use the keyboard’s receiver.";
                    if (modelData.role === "keyboard" && capacity > 1)
                        return "G HUB’s Device Pairing Tool checks mouse compatibility and firmware for this keyboard receiver.";
                    if (modelData.role === "combo")
                        return "To share a receiver between a mouse and keyboard, look for a keyboard receiver with multiple slots.";
                    if (modelData.role === "keyboard")
                        return capacity ? "This keyboard receiver reports one pairing slot." :
                                          "Keyboard receiver. Refresh to check how many slots it has.";
                    return "Receiver type unavailable. The paired devices can’t identify it.";
                }
                readonly property string slotHint: {
                    if (records.some(row => row.conflict))
                        return "The receiver and Linux disagree. Reconnect and refresh before checking which slots are in use.";
                    if (!capacity)
                        return "The receiver didn’t report its capacity. Other pairings may be missing from this list.";
                    if (confirmed === capacity)
                        return capacity === 1 ? "This slot is paired, even when the device sleeps." :
                                                "All slots are paired. Sleeping devices keep their slots.";
                    return "Total pairing slots. An unreadable slot can still be in use.";
                }
                width: list.width - scroll.gutter
                spacing: 3
                Rectangle {
                    width: parent.width
                    height: 32
                    color: "#34444a"
                    radius: 3
                    Ink {
                        objectName: "receiverTitle_" + receiver.index
                        x: 12
                        width: 182
                        height: parent.height
                        text: (receiver.modelData.role === "keyboard" ? "KEYBOARD RECEIVER " :
                               receiver.modelData.role === "mouse" ? "MOUSE RECEIVER " :
                               receiver.modelData.role === "combo" ? "COMBO RECEIVER " :
                               "RECEIVER ") + (receiver.index + 1)
                        font.weight: Font.Black
                        Help { text: receiver.receiverHint }
                    }
                    Ink {
                        objectName: "receiverFirmware_" + receiver.index
                        x: 203
                        width: receiver.firmwareInterface ? parent.width - x - 12 : 174
                        height: parent.height
                        display: true
                        font.pixelSize: 14
                        text: receiver.firmwareInterface ? "Firmware interface · Pairings unavailable" :
                              "Firmware  " + (receiver.modelData.firmware || "—")
                        color: receiver.firmwareInterface ? "#ffbf92" : receiver.modelData.firmware ? "#94eed8" : "#c6d0d5"
                        Help {
                            text: receiver.firmwareInterface ? "Crosspoint leaves this interface to the firmware updater." :
                                  receiver.modelData.firmware ?
                                "Firmware on the USB receiver. Check Device for the mouse or keyboard version." :
                                "Receiver firmware unavailable. Refresh to try again."
                        }
                    }
                    Ink {
                        objectName: "receiverCount_" + receiver.index
                        visible: !receiver.firmwareInterface
                        readonly property var total: receiver.modelData.connections
                        x: 389
                        width: 155
                        height: parent.height
                        display: true
                        font.pixelSize: 14
                        text: total === undefined ? "Connections —" : total + (total === 1 ? " connection" : " connections")
                        color: total === undefined ? "#c6d0d5" : "#94eed8"
                        Help {
                            text: "Connection count reported by the receiver. It doesn’t identify which devices are awake."
                        }
                    }
                    Ink {
                        objectName: "receiverSlots_" + receiver.index
                        visible: !receiver.firmwareInterface
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        height: parent.height
                        display: true
                        font.pixelSize: 14
                        text: receiver.capacity === 1 ? "1 slot" :
                              receiver.capacity ? receiver.capacity + " slots" : "Slots —"
                        color: receiver.capacity ? "#94eed8" : "#c6d0d5"
                        Help { text: receiver.slotHint }
                    }
                }
                Ink {
                    objectName: "receiverNoDevices_" + receiver.index
                    visible: !receiver.firmwareInterface && !receiver.records.length && !receiver.modelData.issue
                    x: 12
                    height: 26
                    text: "No paired devices identified"
                    color: "#c6d0d5"
                }
                Row {
                    visible: !!receiver.records.length
                    x: 12
                    height: 24
                    Ink { width: 67; height: parent.height; stamp: true; text: "Slot" }
                    Ink { width: 196; height: parent.height; stamp: true; text: "Stored pairing" }
                    Ink { width: 254; height: parent.height; stamp: true; text: "Linux device" }
                    Ink { height: parent.height; stamp: true; text: "Status" }
                }
                Repeater {
                    model: receiver.records
                    delegate: Row {
                        id: slot
                        required property var modelData
                        readonly property var unit: modelData.instance
                            ? panel.host.devices.find(device => device.instance === modelData.instance) : undefined
                        readonly property string aliasName: unit && unit.name !== unit.model ? unit.name : ""
                        x: 12
                        height: 26
                        Ink {
                            width: 67
                            height: parent.height
                            display: true
                            text: slot.modelData.position
                        }
                        Ink {
                            width: 196
                            height: parent.height
                            color: slot.modelData.conflict ? "#ffb082" : slot.modelData.stored ? "#f4efe2" : "#c2c8ca"
                            text: slot.modelData.stored || "Unknown"
                        }
                        Ink {
                            objectName: "receiverChild_" + receiver.index + "_" + slot.modelData.position
                            width: 240
                            height: parent.height
                            color: slot.modelData.conflict ? "#ffb082" : slot.modelData.detected ? "#94eed8" : "#c2c8ca"
                            text: slot.aliasName || slot.modelData.detected || "Not detected"
                            Help {
                                text: slot.aliasName ? slot.aliasName + " · " + slot.modelData.detected :
                                      "The device Linux detects in this slot can still be asleep."
                            }
                        }
                        Item { width: 14; height: 1 }
                        Ink {
                            objectName: "receiverStatus_" + receiver.index + "_" + slot.modelData.position
                            height: parent.height
                            display: true
                            font.pixelSize: 14
                            color: slot.unit?.battery ? "#94eed8" : "#c2c8ca"
                            text: slot.unit?.presence === "offline" ? "Offline" : slot.unit?.battery || "—"
                            Help { text: "Latest battery reading for this connection. A dash means no confirmed reading." }
                        }
                    }
                }
                Ink {
                    visible: !!receiver.modelData.issue
                    x: 12
                    width: parent.width - 24
                    height: 25
                    color: "#ffbf92"
                    font.pixelSize: 14
                    text: receiver.modelData.issue ?? ""
                }
            }
        }
    }
    Ink {
        x: 20
        width: parent.width - 169
        y: 274
        height: 46
        wrapMode: Text.WordWrap
        color: "#c6d0d5"
        font.pixelSize: 14
        text: panel.devices.some(device => device.firmwareInterface) ?
              "Keep the receiver connected during a firmware update. Refresh when the update finishes." :
              "A stored pairing stays on the receiver when a device is asleep. Wake the device and refresh to check it again."
    }
    Cap {
        objectName: "receiverRefresh"
        anchors.right: parent.right
        anchors.rightMargin: 18
        y: 279
        width: 115
        height: 38
        enabled: !panel.host.demo && !panel.busy
        text: panel.busy ? "Checking…" : "Refresh"
        ink: panel.busy || enabled ? "#eeeade" : "#879097"
        hint: panel.host.demo ? "Open the regular editor to inspect a receiver." :
              panel.busy ? "Waiting for the receiver." : "Recheck pairings, Linux devices and charge. This leaves all pairings unchanged."
        onClicked: panel.host.refreshReceivers()
    }
}
