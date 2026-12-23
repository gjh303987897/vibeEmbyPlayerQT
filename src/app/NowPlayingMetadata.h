#pragma once

#include "player/MpvVideoItem.h"
#include "viewmodels/AppViewModel.h"

// Display-only metadata shared by the tray and macOS system media controls.
// Never fall back to a playback URL or a full local path.
struct NowPlayingMetadata {
    QString title;
    QString artist;
    QString album;
    QString coverId;

    static QString displayText(const QString& text)
    {
        const auto value = text.simplified();
        if (value.contains("://") || value.startsWith('/') || value.startsWith("\\")
            || value.mid(1, 2) == ":\\" || value.mid(1, 2) == ":/"
            || value.contains("api_key=", Qt::CaseInsensitive) || value.contains("token=", Qt::CaseInsensitive)) {
            return {};
        }
        return value.left(512);
    }

    static NowPlayingMetadata from(AppViewModel& model, const MpvVideoItem& player)
    {
        if (model.privacyMode()) return {};
        if (!player.audioOnly()) {
            return {displayText(model.selectedItemName()), displayText(model.selectedItemSeriesName()), {}, {}};
        }
        auto* music = model.navidrome();
        const auto track = music->active() ? music->queue().value(model.webDavAudioCurrentIndex()).toMap() : QVariantMap{};
        const auto fallback = [](const QString& tag, const QString& name) {
            const auto value = displayText(tag);
            return value.isEmpty() ? displayText(name) : value;
        };
        return {fallback(player.audioTitle(), model.webDavAudioCurrentName()),
                fallback(player.audioArtist(), track.value("artist").toString()),
                fallback(player.audioAlbum(), track.value("album").toString()),
                track.value("cover").toString()};
    }
};
