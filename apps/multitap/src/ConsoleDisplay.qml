pragma ComponentBehavior: Bound
import QtQuick
import Multitap.Panel

Rectangle {
    id: glass
    required property var host
    readonly property var session: host.session
    readonly property var pads: session.gamepad
    readonly property string count: {
        if (session.waiting) return "WAIT"
        if (host.friendsOnly) return "FRIENDS ONLY"
        const parts=[]
        if (session.desktop) parts.push("DESKTOP")
        if (host.activeCount) parts.push(host.activeCount+(host.activeCount===1?" GUEST":" GUESTS"))
        if (host.pending) parts.push(host.pending+" PENDING")
        return parts.length ? parts.join("   ") : host.ready ? "READY" : "IDLE"
    }
    readonly property string status: !pads?.enabled ? "" : !pads.available ? "SHARING ON" :
                                     pads.active ? pads.contributors+" PADS → 1" : "WAITING"
    radius:12
    gradient: Gradient {
        GradientStop { position: 0; color: "#0b0b0f" }
        GradientStop { position: 0.08; color: "#202128" }
        GradientStop { position: 0.94; color: "#202128" }
        GradientStop { position: 1; color: "#686874" }
    }
    Rectangle {
        anchors.fill: parent; anchors.margins:5; radius:9; border.color:"#080e13"
        gradient: Gradient {
            GradientStop { position:0; color:"#080f13" }
            GradientStop { position:0.27; color:"#131f23" }
            GradientStop { position:1; color:"#19292d" }
        }
        Column {
            anchors.centerIn: parent; spacing:2
            Repeater { model: Math.floor((glass.height-18)/3); Rectangle { height:1; width:glass.width-20; color:"#0ca8cbba" } }
        }
        Rectangle {
            anchors.fill:parent; anchors.margins:1; radius:8
            gradient:Gradient {
                orientation:Gradient.Horizontal
                GradientStop {position:0; color:"#02ffffff"}
                GradientStop {position:0.14; color:"#0effffff"}
                GradientStop {position:0.58; color:"#00ffffff"}
            }
        }
    }
    component Pixel: Legend {
        font.family:"Liberation Mono"; font.pixelSize:14; font.bold:true; color:"#a6f9ca"; elide:Text.ElideRight
        anchors.verticalCenter:parent.verticalCenter; anchors.verticalCenterOffset:1
    }
    Row {
        id: meter
        x: 19; anchors.verticalCenter:parent.verticalCenter; height:22; spacing:2
        Repeater {
            model:[5,9,16,9,12,22,10,5]
            Rectangle {
                required property int modelData
                width:2; height:glass.host.activeCount?modelData:3; anchors.verticalCenter:parent.verticalCenter
                color:"#92efb5"
            }
        }
    }
    Pixel {
        x:65; width:right.x-x-15; font.pixelSize:18
        text:(glass.session.title || "Connecting…").toUpperCase()
    }
    Row {
        id:right; anchors.right:parent.right; anchors.rightMargin:20; anchors.verticalCenter:parent.verticalCenter
        height: 26; spacing:16
        Pixel { text:glass.count; color:glass.session.desktop?"#ffbb86":"#a6f9ca" }
        Rectangle { width:1; height:20; anchors.verticalCenter:parent.verticalCenter; color:"#465950"; visible:glass.status!=="" }
        Pixel { text:glass.status; visible:glass.status!=="" }
    }
}
