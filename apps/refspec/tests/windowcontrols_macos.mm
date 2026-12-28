#import <AppKit/AppKit.h>
#include <QWindow>
#include <QTest>
#include "windowcontrols_macos.h"

static NSView *content(QWindow *window)
{
    return (__bridge NSView *)(void *)window->winId();
}

void checkTrafficLights(QWindow *window, double contentLeft)
{
    NSView *view=content(window);
    NSWindow *host=view.window;
    if (!host.titlebarAppearsTransparent || host.titleVisibility!=NSWindowTitleHidden ||
        ![host.title isEqualToString:window->title().toNSString()] || !(host.styleMask & NSWindowStyleMaskResizable))
        qFatal("Expected a titled, resizable window with only its title text hidden");
    CGFloat right=0;
    for (auto type : {NSWindowCloseButton,NSWindowMiniaturizeButton,NSWindowZoomButton}) {
        NSButton *button=[host standardWindowButton:type];
        if (!button.enabled || button.hiddenOrHasHiddenAncestor) qFatal("Missing native control");
        const auto bounds=[button convertRect:button.bounds toView:view];
        if (NSMinX(bounds)<right || NSMaxX(bounds)>=contentLeft || !NSContainsRect(view.bounds,bounds))
            qFatal("Window controls overlap each other or the header");
        const auto onScreen=[host convertRectToScreen:[button convertRect:button.bounds toView:nil]];
        if (!NSContainsRect(host.screen.frame,onScreen))
            qFatal("Window control outside the display at %s",NSStringFromRect(onScreen).UTF8String);
        right=NSMaxX(bounds);
    }
    NSPoint point=NSMakePoint(contentLeft+12,view.isFlipped ? 24 : NSHeight(view.bounds)-24);
    NSView *frame=host.contentView.superview;
    if ([frame hitTest:[view convertPoint:point toView:frame.superview]]!=view)
        qFatal("The native title bar intercepted the Qt header");
}

void cancelFolderSheet(QWindow *window)
{
    if (!QTest::qWaitFor([&] {
        NSWindow *sheet=content(window).window.attachedSheet;
        return [sheet isKindOfClass:NSOpenPanel.class] && sheet.visible;
    })) qFatal("Missing native folder sheet");
    [(NSOpenPanel *)content(window).window.attachedSheet cancel:nil];
    if (!QTest::qWaitFor([&]{return !content(window).window.attachedSheet;}))
        qFatal("Folder sheet did not detach");
}

void checkFullScreenShortcut(QWindow *window)
{
    // Qt announces the requested state before AppKit finishes switching Spaces.
    const auto size=window->size();
    auto *center=NSNotificationCenter.defaultCenter;
    for (auto name : {NSWindowDidEnterFullScreenNotification,NSWindowDidExitFullScreenNotification}) {
        bool finished=false;
        bool *flag=&finished;
        id observer=[center addObserverForName:name object:content(window).window queue:nil
                                    usingBlock:^(NSNotification *) {*flag=true;}];
        QTest::keyClick(window,Qt::Key_F,Qt::ControlModifier|Qt::MetaModifier);
        const bool done=QTest::qWaitFor([&]{return finished;});
        [center removeObserver:observer];
        if (!done) qFatal("Did not receive %s",name.UTF8String);
    }
    if (!QTest::qWaitFor([&]{return window->visibility()==QWindow::Windowed && window->size()==size;}))
        qFatal("Leaving fullscreen did not restore the original window");
}

bool nativeWindowAction(QWindow *window, const QString &action)
{
    NSWindow *host=content(window).window;
    if (action=="windowClose") [host performClose:nil];
    else if (action=="windowMinimize") [host performMiniaturize:nil];
    else if (action=="windowMaximize") [host performZoom:nil];
    else return false;
    return true;
}
