pragma Singleton
import QtQuick

QtObject {
    // QScreen already reports logical pixels. Limit a virtual desktop's
    // available rectangle to the monitor on which the window is opening.
    function available(screen: ScreenInfo): size {
        return Qt.size(Math.min(screen.width, screen.desktopAvailableWidth),
                       Math.min(screen.height, screen.desktopAvailableHeight))
    }
    function opening(window: Window, width: real, height: real): size {
        const area = available(window.screen)
        const scale = Math.min(2, 0.90 * area.width / width, 0.81 * area.height / height)
        return Qt.size(Math.max(window.minimumWidth, Math.round(width * scale)),
                       Math.max(window.minimumHeight, Math.round(height * scale)))
    }
}
