#pragma once

#include <QHash>
#include <QString>
#include <QUrl>

#include <optional>
#include <vector>

struct WebDavProgressRecord {
    QString canonicalUrl;
    QString title;
    QString relativePath;
    QString coverRemoteUrl;
    qint64 positionSeconds { 0 };
    qint64 durationSeconds { 0 };
    bool completed { false };
    bool encryptedHls { false };
    bool privacyMode { false };
    qint64 updatedAtEpochMs { 0 };
};

struct WebDavAudioMetaRecord {
    QString canonicalUrl;
    QString title;
    QString artist;
    QString album;
    qint64 durationSeconds { 0 };
    qint64 updatedAtEpochMs { 0 };
};

struct WebDavMediaMetaRecord {
    QString canonicalUrl;
    QString revision;
    qint64 durationSeconds { 0 };
    int width { 0 };
    int height { 0 };
    QString videoCodec;
    QString audioCodec;
    qint64 bitrate { 0 };
    bool hdr { false };
    int audioTrackCount { 0 };
    int subtitleTrackCount { 0 };
    QString state;
    qint64 updatedAtEpochMs { 0 };
};

struct WebDavShortcutRecord {
    QString canonicalUrl;
    QString name;
    QString relativePath;
    QString category;
    QString contentType;
    qint64 size { -1 };
    bool directory { false };
    bool encryptedHls { false };
    bool privacyMode { false };
    qint64 timestampEpochMs { 0 };
};

class WebDavLocalStore final {
public:
    explicit WebDavLocalStore(QString storagePath = {});

    void setStoragePath(QString storagePath);
    QString storagePath() const { return m_storagePath; }
    void load();
    void save() const;

    // View preferences (persisted per service and section).
    QString layoutFor(const QString& serviceId, const QString& section, const QString& fallback) const;
    void setLayoutFor(const QString& serviceId, const QString& section, const QString& layout);
    QString rowDensity() const { return m_rowDensity; }
    void setRowDensity(const QString& density);
    QString sortFieldFor(const QString& serviceId, const QString& section) const;
    bool sortAscendingFor(const QString& serviceId, const QString& section) const;
    void setSortFor(const QString& serviceId, const QString& section, const QString& field, bool ascending);

    // Continue watching & progress (Stage 2).
    void upsertProgress(const QString& serviceId, const WebDavProgressRecord& record);
    std::optional<WebDavProgressRecord> progressFor(const QString& serviceId,
                                                    const QString& canonicalUrl,
                                                    bool includePrivate) const;
    std::vector<WebDavProgressRecord> continueWatchingFor(const QString& serviceId,
                                                          bool includePrivate,
                                                          int limit = 20) const;

    // Audio metadata cache learned during playback (Stage 3, zero remote probing).
    void upsertAudioMeta(const QString& serviceId, const WebDavAudioMetaRecord& record);
    std::optional<WebDavAudioMetaRecord> audioMetaFor(const QString& serviceId,
                                                      const QString& canonicalUrl) const;
    void upsertMediaMeta(const QString& serviceId, const WebDavMediaMetaRecord& record);
    std::optional<WebDavMediaMetaRecord> mediaMetaFor(const QString& serviceId,
                                                      const QString& canonicalUrl,
                                                      const QString& revision) const;

    // Favorites & recent visits (Stage 4).
    bool isFavorite(const QString& serviceId, const QString& canonicalUrl, bool includePrivate) const;
    bool toggleFavorite(const QString& serviceId, const WebDavShortcutRecord& record);
    void removeFavorite(const QString& serviceId, const QString& canonicalUrl);
    std::vector<WebDavShortcutRecord> favoritesFor(const QString& serviceId, bool includePrivate) const;

    void recordRecentVisit(const QString& serviceId, const WebDavShortcutRecord& record);
    void removeRecentVisit(const QString& serviceId, const QString& canonicalUrl);
    void clearRecentVisits(const QString& serviceId, bool includePrivate);
    std::vector<WebDavShortcutRecord> recentVisitsFor(const QString& serviceId, bool includePrivate) const;

    void clearServiceData(const QString& serviceId);

private:
    struct ServiceState {
        QHash<QString, QString> layouts;
        QHash<QString, QString> sortFields;
        QHash<QString, bool> sortAscending;
        QHash<QString, WebDavProgressRecord> progress;
        QHash<QString, WebDavAudioMetaRecord> audioMeta;
        QHash<QString, WebDavMediaMetaRecord> mediaMeta;
        QHash<QString, WebDavShortcutRecord> favorites;
        std::vector<WebDavShortcutRecord> recentVisits;
    };

    static QString defaultStoragePath();

    QString m_storagePath;
    bool m_loaded { false };
    QString m_rowDensity { QStringLiteral("standard") };
    QHash<QString, ServiceState> m_services;
};
