#import <AppKit/AppKit.h>
#include <QWindow>
#include <algorithm>
#include <cmath>

#include "cocoachrome.h"

int cocoaControlsInset(QWindow *window)
{
    NSView *view = (__bridge NSView *)(void *)window->winId();
    NSWindow *host = view.window;
    if (!host) return 0;

    // Keep the real window title for Mission Control. A unified toolbar
    // lets AppKit center the buttons while Qt draws the strip underneath.
    host.titleVisibility = NSWindowTitleHidden;
    if (!host.toolbar) {
        host.toolbarStyle = NSWindowToolbarStyleUnified;
        host.toolbar = [[NSToolbar alloc] initWithIdentifier:@"ReliquaryHeader"];
    }
    if (host.styleMask & NSWindowStyleMaskFullScreen) return 0;
    CGFloat right = 0;
    for (auto type : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
        NSButton *button = [host standardWindowButton:type];
        if (button && !button.hidden)
            right = std::max(right, NSMaxX([button convertRect:button.bounds toView:view]));
    }
    return std::ceil(right);
}
