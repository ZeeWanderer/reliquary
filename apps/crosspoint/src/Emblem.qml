import QtQuick
import QtQuick.Shapes

Shape {
    width: 42
    height: 36
    preferredRendererType: Shape.CurveRenderer
    ShapePath {
        strokeWidth: -1
        fillColor: "#ffa564"
        PathSvg {
            path: "M0 6 L13 6 L22 15 L16 21 L9 14 L0 14Z M0 28 L10 28 L32 6 L42 6 L42 14 L35 14 L13 36 L0 36 Z M26 28 L32 22 L37 27 L42 27 L42 35 L33 35 Z"
        }
    }
}
