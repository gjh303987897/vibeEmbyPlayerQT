#include <QVariantMap>

#import <MediaPlayer/MediaPlayer.h>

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
