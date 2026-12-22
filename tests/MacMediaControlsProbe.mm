#include <QMenu>
#include <QVariantMap>

#import <AppKit/AppKit.h>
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
