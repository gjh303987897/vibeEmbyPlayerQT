#include "app/WindowAppearanceControllerMac.h"
#include "app/WindowAppearanceController.h"

#include <QGuiApplication>
#include <QQuickWindow>

#include <cmath>

#import <AppKit/AppKit.h>

namespace {
NSString* const unifiedToolbarId = @"VesperMainToolbar";

bool isCocoaPlatform()
{
    return QGuiApplication::platformName() == QLatin1String("cocoa");
}

NSWindow* nativeMacWindow(QQuickWindow* window)
{
    if (!window || !isCocoaPlatform()) {
        return nil;
    }

    const auto viewId = window->winId();
    if (!viewId) {
        return nil;
    }

    auto* view = reinterpret_cast<NSView*>(viewId);
    return view ? [view window] : nil;
}
}

void attachMacChildWindow(QWindow* parent, QWindow* child)
{
    if (!parent || !child || !isCocoaPlatform()) return;
    auto* parentView = reinterpret_cast<NSView*>(parent->winId());
    auto* childView = reinterpret_cast<NSView*>(child->winId());
    NSWindow* parentWindow = parentView ? [parentView window] : nil;
    NSWindow* childWindow = childView ? [childView window] : nil;
    if (!parentWindow || !childWindow || parentWindow == childWindow) return;
    // Qt::Tool windows are NSPanels that hide when the app deactivates, and a
    // transient parent does not order them above a same-level parent. Qt Cocoa
    // also leaves NSWindowStyleMaskResizable on frameless windows, which lets
    // AppKit intercept edge/corner drags and resize `overlay` independently of
    // `pip` (leaving the video at its old size). AppKit child windows stay
    // above and move with their parent while QML handles locked-aspect resize:
    // https://developer.apple.com/documentation/appkit/nswindow/addchildwindow(_:ordered:)
    if (parentWindow.styleMask & NSWindowStyleMaskResizable) {
        parentWindow.styleMask &= ~NSWindowStyleMaskResizable;
    }
    if (childWindow.styleMask & NSWindowStyleMaskResizable) {
        childWindow.styleMask &= ~NSWindowStyleMaskResizable;
    }
    childWindow.hidesOnDeactivate = NO;
    childWindow.ignoresMouseEvents = NO;
    if (childWindow.parentWindow != parentWindow) {
        [childWindow.parentWindow removeChildWindow:childWindow];
        [parentWindow addChildWindow:childWindow ordered:NSWindowAbove];
    }
    [childWindow orderWindow:NSWindowAbove relativeTo:parentWindow.windowNumber];
}

bool hasMacUnifiedToolbar(QQuickWindow* window)
{
    return [nativeMacWindow(window).toolbar.identifier isEqualToString:unifiedToolbarId];
}

static void observeTransition(QObject* context, NSWindow* window, NSNotificationName notification,
                              WindowAppearanceController* controller, QWindow::Visibility visibility)
{
    id token = [NSNotificationCenter.defaultCenter addObserverForName:notification
        object:window queue:nil usingBlock:^(NSNotification*) {
            QMetaObject::invokeMethod(context, [controller, visibility] {
                emit controller->macWindowTransitionFinished(visibility);
            }, Qt::QueuedConnection);
        }];
    QObject::connect(context, &QObject::destroyed, [token] {
        [NSNotificationCenter.defaultCenter removeObserver:token];
    });
}

std::unique_ptr<QObject> observeMacWindowTransitions(QQuickWindow* window, WindowAppearanceController* controller)
{
    NSWindow* nativeWindow = nativeMacWindow(window);
    if (!nativeWindow) return {};
    auto observer = std::make_unique<QObject>();
    observeTransition(observer.get(), nativeWindow, NSWindowDidEnterFullScreenNotification, controller, QWindow::FullScreen);
    observeTransition(observer.get(), nativeWindow, NSWindowDidMiniaturizeNotification, controller, QWindow::Minimized);
    observeTransition(observer.get(), nativeWindow, NSWindowDidDeminiaturizeNotification, controller, QWindow::Windowed);
    return observer;
}

MacTitleBarMetrics applyMacWindowAppearance(QQuickWindow* window, bool darkMode)
{
    MacTitleBarMetrics metrics {};
    @autoreleasepool {
        NSWindow* nsWindow = nativeMacWindow(window);
        if (!nsWindow) {
            return metrics;
        }

        NSAppearanceName appearanceName = darkMode ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua;
        NSAppearance* targetAppearance = [NSAppearance appearanceNamed:appearanceName];
        if (targetAppearance && nsWindow.appearance != targetAppearance) {
            nsWindow.appearance = targetAppearance;
        }

        nsWindow.backgroundColor = darkMode
            ? [NSColor colorWithSRGBRed:10.0 / 255.0 green:10.0 / 255.0 blue:12.0 / 255.0 alpha:1.0]
            : [NSColor colorWithSRGBRed:242.0 / 255.0 green:242.0 / 255.0 blue:247.0 / 255.0 alpha:1.0];

        if (window->visibility() == QWindow::FullScreen || (nsWindow.styleMask & NSWindowStyleMaskFullScreen)) {
            if (hasMacUnifiedToolbar(window)) {
                nsWindow.toolbar = nil;
            }
            return metrics;
        }

        const auto targetMask = nsWindow.styleMask | NSWindowStyleMaskFullSizeContentView;
        if (nsWindow.styleMask != targetMask) {
            nsWindow.styleMask = targetMask;
        }

        nsWindow.titlebarAppearsTransparent = YES;
        nsWindow.titleVisibility = NSWindowTitleHidden;
        nsWindow.movableByWindowBackground = NO;
        if (@available(macOS 11.0, *)) {
            if (!nsWindow.toolbar) {
                nsWindow.toolbarStyle = NSWindowToolbarStyleUnified;
                nsWindow.toolbar = [[[NSToolbar alloc] initWithIdentifier:unifiedToolbarId] autorelease];
            }
            if (nsWindow.titlebarSeparatorStyle != NSTitlebarSeparatorStyleNone) {
                nsWindow.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
            }
        }

        NSButton* zoomButton = [nsWindow standardWindowButton:NSWindowZoomButton];
        if (zoomButton && !zoomButton.hidden) {
            const NSRect buttonInWindow = [zoomButton convertRect:zoomButton.bounds toView:nil];
            metrics.leftInset = static_cast<int>(std::ceil(NSMaxX(buttonInWindow))) + 14;
        } else {
            metrics.leftInset = 80;
        }

        const CGFloat topInset = nsWindow.frame.size.height - NSMaxY(nsWindow.contentLayoutRect);
        metrics.titleBarHeight = topInset > 0.0 ? static_cast<int>(std::round(topInset)) : 28;
    }
    return metrics;
}

void performMacTitleBarDoubleClick(QQuickWindow* window)
{
    @autoreleasepool {
        NSWindow* nsWindow = nativeMacWindow(window);
        if (!nsWindow || (nsWindow.styleMask & NSWindowStyleMaskFullScreen) != 0) {
            return;
        }

        NSString* action = [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleActionOnDoubleClick"];
        if ([action isEqualToString:@"None"]) {
            return;
        }
        if ([action isEqualToString:@"Minimize"]) {
            [nsWindow performMiniaturize:nil];
            return;
        }
        [nsWindow performZoom:nil];
    }
}
