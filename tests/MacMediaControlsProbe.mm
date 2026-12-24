#include <QMenu>
#include <QVariantMap>
#include <QWindow>

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <MediaPlayer/MediaPlayer.h>

QStringList macVisibleMenuItems(QMenu* menu)
{
    QStringList entries;
    for (NSMenuItem* item in menu->toNSMenu().itemArray) {
        if (item.hidden) continue;
        if (item.isSeparatorItem) entries.append("-");
        else if (item.image) entries.append(QString::fromNSString(item.title));
    }
    return entries;
}

bool macOverlayAttachedAbove(QWindow* parent, QWindow* child)
{
    @autoreleasepool {
        if (!parent || !child) return false;
        auto* parentView = reinterpret_cast<NSView*>(parent->winId());
        auto* childView = reinterpret_cast<NSView*>(child->winId());
        NSWindow* parentWindow = parentView ? [parentView window] : nil;
        NSWindow* childWindow = childView ? [childView window] : nil;
        if (!parentWindow || !childWindow) return false;
        if (childWindow.parentWindow != parentWindow || !childWindow.isVisible
            || childWindow.hidesOnDeactivate || childWindow.ignoresMouseEvents
            || (parentWindow.styleMask & NSWindowStyleMaskResizable)
            || (childWindow.styleMask & NSWindowStyleMaskResizable)) {
            return false;
        }
        CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID);
        if (!list) return true;
        int parentIndex = -1;
        int childIndex = -1;
        const CFIndex count = CFArrayGetCount(list);
        for (CFIndex i = 0; i < count; ++i) {
            auto* info = static_cast<NSDictionary*>(CFArrayGetValueAtIndex(list, i));
            const auto number = [info[(__bridge NSString*)kCGWindowNumber] integerValue];
            if (number == parentWindow.windowNumber) parentIndex = static_cast<int>(i);
            else if (number == childWindow.windowNumber) childIndex = static_cast<int>(i);
        }
        CFRelease(list);
        return childIndex >= 0 && parentIndex >= 0 && childIndex < parentIndex;
    }
}

QVariantMap macNowPlayingSnapshot()
{
    @autoreleasepool {
        auto* center = MPNowPlayingInfoCenter.defaultCenter;
        auto* info = center.nowPlayingInfo;
        if (!info.count) return {};
        auto* commands = MPRemoteCommandCenter.sharedCommandCenter;
        return {
            {"title", QString::fromNSString(info[MPMediaItemPropertyTitle])},
            {"artist", QString::fromNSString(info[MPMediaItemPropertyArtist])},
            {"album", QString::fromNSString(info[MPMediaItemPropertyAlbumTitle])},
            {"cover", info[MPMediaItemPropertyArtwork] != nil},
            {"duration", [info[MPMediaItemPropertyPlaybackDuration] doubleValue]},
            {"position", [info[MPNowPlayingInfoPropertyElapsedPlaybackTime] doubleValue]},
            {"rate", [info[MPNowPlayingInfoPropertyPlaybackRate] doubleValue]},
            {"paused", center.playbackState == MPNowPlayingPlaybackStatePaused},
            {"video", [info[MPNowPlayingInfoPropertyMediaType] unsignedIntegerValue] == MPNowPlayingInfoMediaTypeVideo},
            {"canSeek", bool(commands.changePlaybackPositionCommand.enabled)},
            {"previous", bool(commands.previousTrackCommand.enabled)},
            {"next", bool(commands.nextTrackCommand.enabled)},
            {"skip", bool(commands.skipForwardCommand.enabled)},
            {"asset", info[MPNowPlayingInfoPropertyAssetURL] != nil}
        };
    }
}
