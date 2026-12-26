pragma ComponentBehavior: Bound
import QtQuick
import "Materials.js" as Materials

Item {
    id: mark
    readonly property var paperFinish: Window.window?.paperFinish ?? Materials.builtin("classic").paper
    readonly property var printingFinish: Window.window?.printingFinish ?? Materials.builtin("classic").printing
    required property string provider
    property int season: 0
    property bool miniature: false
    property bool emphasized: false
    readonly property color ink: provider === "imdb" ? mark.printingFinish.imdb : provider === "tmdb" ? mark.printingFinish.tmdb : mark.printingFinish.anilist
    implicitWidth: miniature ? (provider === "anilist" ? 22 : 30)
        : provider === "imdb" ? 68 : provider === "tmdb" ? 75 : season ? 62 : 35
    implicitHeight: miniature ? (provider === "anilist" ? 19 : 17) : 30
    rotation: provider === "imdb" ? -1.5 : provider === "tmdb" ? 1.05 : -1.1
    opacity: emphasized || miniature ? 1 : 0.92

    Image {
        anchors.fill: parent
        sourceSize: Qt.size(width*2,height*2)
        source: "qrc:/stamps/" + (mark.season ? "season" : mark.provider) + ".svg"
    }
    // Keep the seal intact at fractional scales and fit S1 through S500.
    Ink {
        visible: mark.season > 0
        text: mark.season ? "S" + mark.season : ""
        anchors.verticalCenter: parent.verticalCenter
        x: 32; width: 24
        horizontalAlignment: Text.AlignHCenter
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10
        mono: true; font.bold: true; font.pixelSize: 15
        color: "#214875"
    }
    Image {
        anchors.fill: parent
        opacity: mark.paperFinish.wear
        source: mark.miniature ? "" : "qrc:/materials/ink.png"
    }
}
