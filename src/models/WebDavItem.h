#pragma once

#include <QString>
#include <QUrl>

struct WebDavQuota {
    qint64 availableBytes { -1 };
    qint64 usedBytes { -1 };

    bool isValid() const { return availableBytes >= 0 || usedBytes >= 0; }
};

struct WebDavItem {
    QString name;
    QUrl url;
    QString relativePath;
    QString contentType;
    QString lastModified;
    qint64 lastModifiedEpochMs { -1 };
    QString etag;
    qint64 size { -1 };
    bool directory { false };
    bool playable { false };
    bool audioPlayable { false };
    bool encryptedHls { false };
    QString category { QStringLiteral("file") };
    QString identifierPreview;
    QString sourceFileName;
    // Whether the async M3U8S metadata read for this manifest has answered. Listing
    // rows know an encrypted package exists before its manifest has been fetched, so
    // this is what lets the view show a loading indicator instead of an empty row that
    // fills in later. A failed read counts as answered and leaves both fields empty.
    bool m3u8sMetadataResolved { false };
    QUrl coverRemoteUrl;
    QString coverLocalUrl;
    qint64 resumePositionSeconds { 0 };
    qint64 knownDurationSeconds { 0 };
    bool completed { false };
    QString audioTitle;
    QString audioArtist;
    QString audioAlbum;
    // Media information is filled lazily by WebDavMediaProbe. Zero/empty
    // values mean that the item has not been measured yet.
    qint64 mediaDurationSeconds { 0 };
    int videoWidth { 0 };
    int videoHeight { 0 };
    QString videoCodec;
    QString audioCodec;
    qint64 mediaBitrate { 0 };
    bool hdr { false };
    int audioTrackCount { 0 };
    int subtitleTrackCount { 0 };
    QString mediaProbeState;
    QString mediaRevision;
    bool favorite { false };
};
