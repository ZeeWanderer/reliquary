pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Flow {
    id: links
    required property var drawer
    required property var sites
    spacing: 8
    Repeater {
        model: links.sites
        delegate: AbstractButton {
            id: site
            required property var modelData
            readonly property string brand: modelData.name
            readonly property bool imdb: brand === "IMDb"
            readonly property bool ani: brand === "AniList"
            readonly property bool tmdb: brand === "TMDB"
            readonly property bool badge: imdb || ani || tmdb
            text: brand + (modelData.detail ? " · "+modelData.detail : "")
            Accessible.name: text
            hoverEnabled: true
            width: Math.min(links.width,ink.implicitWidth + (badge ? 7 : 15))
            height: 30
            onClicked: links.drawer.openLink(modelData.url)
            CardHint { offered: site.hovered && !site.down; text: site.text+"  ·  "+site.modelData.host }
            MouseArea {
                anchors.fill: parent; acceptedButtons: Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: options.popup()
                PaperMenu {
                    id: options; width: 184
                    PaperItem { text: "Open link"; onTriggered: links.drawer.openLink(site.modelData.url) }
                    PaperItem { text: "Copy address"; onTriggered: links.drawer.copy(site.modelData.url) }
                }
            }
            background: Rectangle {
                color: site.down ? "#20462d10" : site.hovered ? "#13235b52" : "transparent"
                radius: 3
                border.color: site.badge ? "transparent" : "#757c7354"
            }
            contentItem: Item {
                Row {
                    id: ink; anchors.centerIn: parent
                    spacing: 6
                    AniListMark { visible: site.ani; anchors.verticalCenter: parent.verticalCenter }
                    Rectangle {
                        visible: site.imdb || site.tmdb
                        width: site.imdb ? 52 : 57
                        height: 25; radius: 3
                        color: site.imdb ? "#e6bb4a" : "#22615e"
                        border.color: site.imdb ? "#b28b30" : "#34362e"
                        anchors.verticalCenter: parent.verticalCenter
                        rotation: site.imdb ? -2 : -1
                        Ink {
                            anchors.centerIn: parent
                            text: site.brand
                            color: site.imdb ? "#2f2b1f" : "#cde7c1"
                            font.pixelSize: site.imdb ? 17 : 13; font.bold: true
                            font.letterSpacing: site.imdb ? -0.8 : 0.4
                        }
                        Image { anchors.fill: parent; anchors.margins: 1; source: "qrc:/materials/paper.png"; fillMode: Image.Tile }
                    }
                    Ink {
                        visible: !!text
                        text: site.ani ? (site.modelData.detail || "AniList") :
                              site.badge ? site.modelData.detail : site.text
                        width: Math.min(implicitWidth,Math.max(24,links.width-(site.badge ? 96 : 48)))
                        anchors.verticalCenter: parent.verticalCenter
                        font.pixelSize: 14; font.bold: true; font.underline: site.hovered
                        color: "#235571"
                    }
                    Ink { text: "↗"; font.pixelSize: 13; color: "#416460"; anchors.verticalCenter: parent.verticalCenter }
                }
            }
        }
    }
}
