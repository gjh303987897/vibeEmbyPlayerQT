#include "app/MacMediaControls.h"

#include "player/MpvVideoItem.h"
#include "utils/AppLogger.h"
#include "viewmodels/AppViewModel.h"

#include <QElapsedTimer>
#include <QImageReader>
#include <QPointer>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <vector>

#import <AppKit/AppKit.h>
#import <MediaPlayer/MediaPlayer.h>

namespace {
constexpr double skipSeconds = 15.0;

bool seekable(const MpvVideoItem& player)
{
    return !player.liveStream() && std::isfinite(player.duration()) && player.duration() > 0;
}

QString displayText(const QString& text)
{
    const auto value = text.simplified();
    if (value.contains("://") || value.startsWith('/') || value.contains("api_key=", Qt::CaseInsensitive)) {
        return {};
    }
    return value.left(512);
}

QImage readArtwork(const QString& path)
{
    QImageReader reader(path);
    const auto size = reader.size();
    if (!size.isValid() || size.isEmpty() || size.width() > 8192 || size.height() > 8192) {
        return {};
    }
    if (size.width() > 600 || size.height() > 600) {
        reader.setScaledSize(size.scaled(600, 600, Qt::KeepAspectRatio));
    }
    return reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

MPMediaItemArtwork* mediaArtwork(const QImage& image)
{
    CGImageRef pixels = image.toCGImage();
    if (!pixels) return nil;
    NSImage* original = [[NSImage alloc] initWithCGImage:pixels size:NSZeroSize];
    CGImageRelease(pixels);
    return [[MPMediaItemArtwork alloc] initWithBoundsSize:original.size requestHandler:^NSImage*(CGSize size) {
        NSImage* result = [original copy];
        result.size = size;
        return result;
    }];
}

class MacMediaControls final : public QObject {
public:
    MacMediaControls(MpvVideoItem& player, AppViewModel& model)
        : QObject(&player), m_player(player), m_model(model)
    {
        connect(&player, &MpvVideoItem::playbackRestarted, this, [this] {
            if (m_player.source().isEmpty()) return;
            if (!m_active) {
                m_active = true;
                registerCommands();
                AppLogger::info("media-controls", "Started macOS Now Playing session");
            }
            publish();
        });
        connect(&player, &MpvVideoItem::sourceChanged, this, &MacMediaControls::clear);
        connect(&player, &MpvVideoItem::playbackStopped, this, &MacMediaControls::clear);
        connect(&player, &MpvVideoItem::playbackEnded, this, [this](double, bool ended, bool failed) {
            if (ended || failed) clear();
        });
        connect(&player, &MpvVideoItem::playbackStateChanged, this, [this] {
            if (!m_active || !m_clock.isValid()) return;
            const auto predicted = m_position + m_rate * m_clock.elapsed() / 1000.0;
            if (m_paused != m_player.paused() || m_rate != rate() || m_duration != m_player.duration()
                || std::abs(m_player.position() - predicted) > 1.0) {
                publish();
            }
        });
        connect(&player, &MpvVideoItem::speedChanged, this, &MacMediaControls::publish);
        connect(&player, &MpvVideoItem::liveStreamChanged, this, &MacMediaControls::publish);
        connect(&player, &MpvVideoItem::audioMetadataChanged, this, &MacMediaControls::publish);
        connect(&player, &MpvVideoItem::audioCoverChanged, this, &MacMediaControls::publish);
        connect(&model, &AppViewModel::selectedItemChanged, this, &MacMediaControls::publish);
        connect(&model, &AppViewModel::privacyModeChanged, this, &MacMediaControls::publish);
        connect(&model, &AppViewModel::webDavAudioRepeatModeChanged, this, &MacMediaControls::publish);
        connect(&model, &AppViewModel::webDavAudioPlaybackChanged, this, &MacMediaControls::publish);
        connect(model.navidrome(), &NavidromeViewModel::artworkReady, this, [this](const QString& id) {
            if (id == m_coverId) publish();
        });
    }

    ~MacMediaControls() override { clear(); }

private:
    double rate() const
    {
        return m_player.paused() || m_player.buffering() || m_player.seeking() || m_player.loading()
            ? 0.0 : m_player.speed();
    }

    void bind(MPRemoteCommand* command, MacMediaCommand action)
    {
        const QPointer<MacMediaControls> guard(this);
        const auto generation = m_generation;
        id token = [command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent* event) {
            double position = 0;
            if (action == MacMediaCommand::Seek) {
                if (![event isKindOfClass:MPChangePlaybackPositionCommandEvent.class]) {
                    return MPRemoteCommandHandlerStatusCommandFailed;
                }
                position = ((MPChangePlaybackPositionCommandEvent*)event).positionTime;
                if (!std::isfinite(position)) return MPRemoteCommandHandlerStatusCommandFailed;
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                if (guard && guard->m_active && guard->m_generation == generation && event.command.enabled) {
                    handleMacMediaCommand(guard->m_player, guard->m_model, action, position);
                }
            });
            return MPRemoteCommandHandlerStatusSuccess;
        }];
        m_handlers.emplace_back(command, token);
    }

    void registerCommands()
    {
        auto* center = MPRemoteCommandCenter.sharedCommandCenter;
        bind(center.playCommand, MacMediaCommand::Play);
        bind(center.pauseCommand, MacMediaCommand::Pause);
        bind(center.togglePlayPauseCommand, MacMediaCommand::Toggle);
        bind(center.changePlaybackPositionCommand, MacMediaCommand::Seek);
        bind(center.previousTrackCommand, MacMediaCommand::Previous);
        bind(center.nextTrackCommand, MacMediaCommand::Next);
        center.skipBackwardCommand.preferredIntervals = @[@(skipSeconds)];
        center.skipForwardCommand.preferredIntervals = @[@(skipSeconds)];
        bind(center.skipBackwardCommand, MacMediaCommand::SkipBackward);
        bind(center.skipForwardCommand, MacMediaCommand::SkipForward);
    }

    void updateArtwork(const QUrl& url)
    {
        const auto path = url.isLocalFile() ? url.toLocalFile() : QString{};
        if (path == m_artworkPath) return;
        m_artworkPath = path;
        m_artwork = nil;
        if (path.isEmpty()) return;
        QtConcurrent::run(readArtwork, path).then(this, [this, path](const QImage& image) {
            if (m_active && path == m_artworkPath && !image.isNull()) {
                m_artwork = mediaArtwork(image);
                publish();
            }
        });
    }

    void publish()
    {
        if (!m_active) return;
        const bool audio = m_player.audioOnly();
        const bool queue = audio && !m_player.liveStream() && m_model.webDavAudioPlaybackActive()
            && m_model.webDavAudioQueueCount() > 1;
        const bool repeat = m_model.webDavAudioRepeatMode() == "all";
        const int index = m_model.webDavAudioCurrentIndex();
        auto* commands = MPRemoteCommandCenter.sharedCommandCenter;
        commands.playCommand.enabled = m_player.paused();
        commands.pauseCommand.enabled = !m_player.paused();
        commands.togglePlayPauseCommand.enabled = YES;
        commands.changePlaybackPositionCommand.enabled = seekable(m_player);
        commands.previousTrackCommand.enabled = queue && (repeat || index > 0);
        commands.nextTrackCommand.enabled = queue && (repeat || index + 1 < m_model.webDavAudioQueueCount());
        commands.skipBackwardCommand.enabled = !queue && seekable(m_player);
        commands.skipForwardCommand.enabled = !queue && seekable(m_player);

        QString title, artist, album;
        QUrl cover;
        m_coverId.clear();
        if (!m_model.privacyMode()) {
            title = displayText(audio ? m_model.webDavAudioCurrentName() : m_model.selectedItemName());
            artist = displayText(m_model.selectedItemSeriesName());
            if (audio) {
                auto* music = m_model.navidrome();
                const auto track = music->active() ? music->queue().value(index).toMap() : QVariantMap{};
                if (!m_player.audioTitle().isEmpty()) title = displayText(m_player.audioTitle());
                artist = displayText(m_player.audioArtist().isEmpty() ? track.value("artist").toString() : m_player.audioArtist());
                album = displayText(m_player.audioAlbum().isEmpty() ? track.value("album").toString() : m_player.audioAlbum());
                cover = m_player.audioCoverUrl();
                if (cover.isEmpty()) {
                    m_coverId = track.value("cover").toString();
                    if (!m_coverId.isEmpty()) cover = QUrl(music->artwork(m_coverId));
                }
            }
        }
        updateArtwork(cover);
        m_clock.start();
        m_position = m_player.position();
        m_duration = m_player.duration();
        m_rate = rate();
        m_paused = m_player.paused();
        auto* info = [NSMutableDictionary dictionary];
        info[MPMediaItemPropertyTitle] = title.isEmpty() ? @"Vesper" : title.toNSString();
        if (!artist.isEmpty()) info[MPMediaItemPropertyArtist] = artist.toNSString();
        if (!album.isEmpty()) info[MPMediaItemPropertyAlbumTitle] = album.toNSString();
        if (m_artwork) info[MPMediaItemPropertyArtwork] = m_artwork;
        info[MPNowPlayingInfoPropertyMediaType] = @(audio ? MPNowPlayingInfoMediaTypeAudio : MPNowPlayingInfoMediaTypeVideo);
        info[MPNowPlayingInfoPropertyIsLiveStream] = @(m_player.liveStream());
        info[MPNowPlayingInfoPropertyPlaybackRate] = @(m_rate);
        if (seekable(m_player)) {
            info[MPMediaItemPropertyPlaybackDuration] = @(m_duration);
            info[MPNowPlayingInfoPropertyElapsedPlaybackTime] = @(std::clamp(m_position, 0.0, m_duration));
        }
        auto* center = MPNowPlayingInfoCenter.defaultCenter;
        center.nowPlayingInfo = info;
        center.playbackState = m_paused ? MPNowPlayingPlaybackStatePaused : MPNowPlayingPlaybackStatePlaying;
    }

    void clear()
    {
        if (!m_active) return;
        m_active = false;
        ++m_generation;
        for (const auto& [command, token] : m_handlers) {
            command.enabled = NO;
            [command removeTarget:token];
        }
        m_handlers.clear();
        m_coverId.clear();
        m_artworkPath.clear();
        m_artwork = nil;
        m_clock.invalidate();
        MPNowPlayingInfoCenter.defaultCenter.playbackState = MPNowPlayingPlaybackStateStopped;
        MPNowPlayingInfoCenter.defaultCenter.nowPlayingInfo = nil;
        AppLogger::info("media-controls", "Cleared macOS Now Playing session");
    }

    MpvVideoItem& m_player;
    AppViewModel& m_model;
    std::vector<std::pair<MPRemoteCommand*, id>> m_handlers;
    quint64 m_generation = 0;
    bool m_active = false;
    bool m_paused = false;
    double m_position = 0;
    double m_duration = 0;
    double m_rate = 0;
    QElapsedTimer m_clock;
    QString m_coverId;
    QString m_artworkPath;
    MPMediaItemArtwork* m_artwork = nil;
};
}

void handleMacMediaCommand(MpvVideoItem& player, AppViewModel& viewModel, MacMediaCommand command, double position)
{
    if (player.source().isEmpty()) return;
    using enum MacMediaCommand;
    switch (command) {
    case Play: player.resume(); break;
    case Pause: player.pause(); break;
    case Toggle: player.togglePause(); break;
    case Seek:
        if (seekable(player) && std::isfinite(position)) {
            player.seekAbsolute(std::clamp(position, 0.0, player.duration()));
        }
        break;
    case Previous:
    case Next:
        if (player.audioOnly() && !player.liveStream()) viewModel.skipWebDavAudioTrack(command == Next ? 1 : -1);
        break;
    case SkipBackward:
    case SkipForward:
        if (seekable(player)) player.seekRelative(command == SkipForward ? skipSeconds : -skipSeconds);
        break;
    }
}

void attachMacMediaControls(MpvVideoItem& player, AppViewModel& viewModel)
{
    new MacMediaControls(player, viewModel);
}
