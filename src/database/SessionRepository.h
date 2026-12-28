#pragma once

#include "models/DailyUsageStat.h"
#include "models/IptvChannel.h"
#include "models/IptvPlaylist.h"
#include "models/LinkPlaybackHistoryItem.h"
#include "models/LocalMediaRoot.h"
#include "models/PlaybackHistoryItem.h"
#include "models/ScheduledPlaybackTask.h"
#include "models/ServiceCard.h"
#include "models/UserSession.h"
#include "database/SessionTokenCipher.h"

#include <QByteArray>
#include <QDateTime>
#include <QSettings>
#include <QSet>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

#include <array>
#include <expected>
#include <optional>
#include <vector>

struct RecommendationCacheRecord final {
    QByteArray payload;
    QDateTime refreshedAt;
};

class SessionRepository final {
public:
    enum class OpenMode { ReadWrite, ReadOnly };
    explicit SessionRepository(QString connectionName = QStringLiteral("vibeplayer_session"),
                               QString databasePathOverride = {},
                               OpenMode openMode = OpenMode::ReadWrite,
                               SessionTokenCipher::Protection tokenProtection = SessionTokenCipher::Protection::PlatformDefault);
    ~SessionRepository();

    std::expected<void, QString> initialize();
    std::expected<void, QString> saveSession(const UserSession& session);
    std::expected<void, QString> saveServer(const ServerConfig& server);
    std::expected<void, QString> saveIptvPlaylist(const ServerConfig& server,
                                                  const IptvPlaylist& playlist,
                                                  const std::vector<IptvChannel>& channels);
    std::expected<void, QString> updateIptvChannelProbe(const QString& playlistId,
                                                        const QString& channelId,
                                                        int width,
                                                        int height,
                                                        qint64 bitrate,
                                                        const QString& codec,
                                                        const QString& state,
                                                        const std::vector<IptvStreamInfo>& streamInfo = {});
    std::expected<void, QString> addDailyUsage(const ServerConfig& server,
                                               bool privacyMode,
                                               qint64 watchSeconds,
                                               qint64 networkBytesIn,
                                               qint64 networkBytesOut,
                                               qint64 keepAliveNetworkBytesIn,
                                               qint64 keepAliveNetworkBytesOut,
                                               QDateTime bucket = QDateTime::currentDateTime());
    std::expected<std::array<qint64, 24>, QString> loadHourlyWatchStats(bool includePrivacyMode);
    std::expected<std::vector<DailyUsageStat>, QString> loadDailyUsageStats(bool includePrivacyMode);
    std::expected<void, QString> pruneOldDailyUsage();
    std::expected<void, QString> pruneOldHistory();
    std::expected<void, QString> saveLinkPlaybackHistory(const LinkPlaybackHistoryItem& item);
    std::expected<std::vector<LinkPlaybackHistoryItem>, QString> loadLinkPlaybackHistory(bool includePrivacyMode = false);
    std::expected<void, QString> deleteLinkPlaybackHistory(const QString& recordId);
    std::expected<void, QString> savePlaybackHistory(const PlaybackHistoryItem& item);
    std::expected<std::vector<PlaybackHistoryItem>, QString> loadPlaybackHistory(
        bool includePrivacyMode, int startIndex, int limit,
        PlaybackHistorySource source = PlaybackHistorySource::Unknown, PlaybackHistoryFilter filter = {});
    std::expected<std::vector<PlaybackHistoryDay>, QString> loadPlaybackHistoryBreakdown(
        bool includePrivacyMode, PlaybackHistorySource source = PlaybackHistorySource::Unknown,
        PlaybackHistoryFilter filter = {});
    std::expected<QStringList, QString> loadPlaybackHistoryDates(bool includePrivacyMode);
    std::expected<std::vector<PlaybackHistoryItem>, QString> loadPlaybackHistoryForDate(
        bool includePrivacyMode,
        const QDate& date);
    std::expected<void, QString> updatePlaybackHistoryProgress(const QString& recordId,
                                                               qint64 positionSeconds,
                                                               qint64 durationSeconds,
                                                               bool completed,
                                                               const QDateTime& updatedAt);
    std::expected<void, QString> deletePlaybackHistory(const QString& recordId);
    std::expected<int, QString> deletePlaybackHistoryBatch(const QSet<QString>& ids, bool includePrivacyMode,
                                                          PlaybackHistorySource source, PlaybackHistoryFilter filter = {});
    std::expected<void, QString> deletePlaybackHistoryForDate(bool includePrivacyMode,
                                                              const QDate& date);
    std::expected<std::vector<ServiceCard>, QString> loadServiceCards(bool privacyMode);
    std::expected<std::vector<ServiceCard>, QString> loadAllServiceCards();
    std::expected<std::optional<IptvPlaylist>, QString> loadIptvPlaylist(const QString& serviceId);
    std::expected<std::vector<IptvChannel>, QString> loadIptvChannels(const QString& serviceId);
    std::expected<std::vector<LocalMediaRoot>, QString> loadLocalMediaRoots();
    std::expected<void, QString> saveLocalMediaRoot(const LocalMediaRoot& root);
    std::expected<void, QString> deleteLocalMediaRoot(const QString& rootId);
    std::expected<std::vector<ScheduledPlaybackTask>, QString> loadScheduledPlaybackTasks(bool privacyMode);
    std::expected<void, QString> saveScheduledPlaybackTask(const ScheduledPlaybackTask& task);
    std::expected<void, QString> deleteScheduledPlaybackTask(const QString& taskId);
    std::expected<QStringList, QString> scheduledPlaybackTaskIds();
    std::expected<void, QString> setScheduledPlaybackTaskLastRun(const QString& taskId, const QString& date);
    QString scheduledPlaybackCheckpoint(bool privateMode) const;
    void setScheduledPlaybackCheckpoint(bool privateMode, const QString& timestamp);
    QStringList pendingMissedScheduledPlaybackTaskIds() const;
    void setPendingMissedScheduledPlaybackTaskIds(const QStringList& taskIds);
    std::expected<std::optional<UserSession>, QString> loadLastSession();
    struct TokenHint {
        QString reference;
        QString token;
    };
    std::expected<std::optional<UserSession>, QString> loadSession(const QString& serverId, TokenHint* hint = nullptr);
    std::expected<std::optional<RecommendationCacheRecord>, QString> loadEmbyRecommendationCache(
        const QString& serverId,
        const QString& userId);
    std::expected<void, QString> saveEmbyRecommendationCache(const QString& serverId,
                                                             const QString& userId,
                                                             const QByteArray& payload,
                                                             const QDateTime& refreshedAt);
    std::expected<void, QString> clearEmbyRecommendationCaches();
    std::expected<void, QString> deleteServer(const QString& serverId, bool deleteLocalData);
    std::expected<void, QString> moveServer(const QString& serverId, int direction, bool privacyMode);
    std::expected<void, QString> moveServerTo(const QString& serverId, int targetIndex, bool privacyMode);
    std::expected<void, QString> setServerPrivateMode(const QString& serverId, bool privateMode);
    std::expected<void, QString> clearSession();
    std::expected<void, QString> clearServerSession(const QString& serverId);
    bool databaseExists() const;
    QString scheduledPlaybackLockPath() const { return databasePath() + QStringLiteral(".scheduled-playback.lock"); }

    bool privacyPinConfigured() const;
    QString privacyPinSalt() const;
    QString privacyPinHash() const;
    void refreshSettings() { m_settings.sync(); }
    void setPrivacyPinHash(const QString& salt, const QString& hash);
    bool minimizeToTray() const;
    void setMinimizeToTray(bool enabled);
    QString themeMode() const;
    void setThemeMode(const QString& mode);
    QString languageMode() const;
    void setLanguageMode(const QString& mode);
    QString interfaceFontFamily() const;
    void setInterfaceFontFamily(const QString& family);
    int historyRetentionDays() const;
    void setHistoryRetentionDays(int days);
    QString embyHomeLayout() const;
    void setEmbyHomeLayout(const QString& layout);
    QString jellyfinHomeLayout() const;
    void setJellyfinHomeLayout(const QString& layout);
    QString playerLayout() const;
    void setPlayerLayout(const QString& layout);
    int playerVolume() const;
    void setPlayerVolume(int volume);
    bool preferVulkanVideoOutput() const;
    void setPreferVulkanVideoOutput(bool enabled);
    QString videoOutputMemory() const;
    void setVideoOutputMemory(const QString& memory);
    QStringList playerHudMetrics() const;
    void setPlayerHudMetrics(const QStringList& metrics);
    bool playerHudAlwaysVisible() const;
    void setPlayerHudAlwaysVisible(bool enabled);
    bool playerHardwareDecoding() const;
    void setPlayerHardwareDecoding(bool enabled);
    bool playerSmoothInterpolation() const;
    void setPlayerSmoothInterpolation(bool enabled);
    double playerSubtitleScale() const;
    void setPlayerSubtitleScale(double scale);
    bool playerShowRemainingTime() const;
    void setPlayerShowRemainingTime(bool enabled);
    int serviceCardSizePercent() const;
    void setServiceCardSizePercent(int percent);
    bool pageTransitionsEnabled() const;
    void setPageTransitionsEnabled(bool enabled);
    QStringList embyRecommendationExcludedGenres() const;
    void setEmbyRecommendationExcludedGenres(const QStringList& genres);
    QStringList embyRecommendationAvailableGenres() const;
    void setEmbyRecommendationAvailableGenres(const QStringList& genres);
    QString defaultDownloadDirectory() const;
    void setDefaultDownloadDirectory(const QString& directory);
    bool webDavShowM3u8sIdentifier() const;
    void setWebDavShowM3u8sIdentifier(bool enabled);
    bool webDavShowM3u8sSourceFileName() const;
    void setWebDavShowM3u8sSourceFileName(bool enabled);
    QString tsslBackupTarget() const;
    void setTsslBackupTarget(const QString& target);
    QString tsslBackupLocalPath() const;
    void setTsslBackupLocalPath(const QString& path);
    QString tsslBackupWebDavServiceId() const;
    void setTsslBackupWebDavServiceId(const QString& serviceId);
    QString tsslBackupWebDavPath() const;
    void setTsslBackupWebDavPath(const QString& path);
    QString tsslBackupS3Endpoint() const;
    void setTsslBackupS3Endpoint(const QString& endpoint);
    QString tsslBackupS3Bucket() const;
    void setTsslBackupS3Bucket(const QString& bucket);
    QString tsslBackupS3Region() const;
    void setTsslBackupS3Region(const QString& region);
    QString tsslBackupS3Prefix() const;
    void setTsslBackupS3Prefix(const QString& prefix);
    QString tsslBackupS3AccessKey() const;
    void setTsslBackupS3AccessKey(const QString& accessKey);
    QString m3u8sOutputDirectory() const;
    QString encryptedHlsRestoreOutputDirectory() const;
    void setEncryptedHlsRestoreOutputDirectory(const QString& directory);
    QString encryptedHlsRestoreFormat() const;
    void setEncryptedHlsRestoreFormat(const QString& format);
    void setM3u8sOutputDirectory(const QString& directory);
    QString m3u8sFfmpegExecutable() const;
    void setM3u8sFfmpegExecutable(const QString& executablePath);
    QString m3u8sOutputMode() const;
    void setM3u8sOutputMode(const QString& mode);
    QString m3u8sWebDavServiceId() const;
    void setM3u8sWebDavServiceId(const QString& serviceId);
    QString m3u8sWebDavPath() const;
    void setM3u8sWebDavPath(const QString& path);
    QString m3u8sFallbackDirectory() const;
    void setM3u8sFallbackDirectory(const QString& directory);
    QString m3u8sTemporaryDirectory() const;
    void setM3u8sTemporaryDirectory(const QString& directory);
    bool m3u8sKeepSuccessfulLocal() const;
    void setM3u8sKeepSuccessfulLocal(bool keep);
    QString m3u8sVideoEncoding() const;
    void setM3u8sVideoEncoding(const QString& encoding);
    QStringList m3u8sAutoVideoCodecs() const;
    void setM3u8sAutoVideoCodecs(const QStringList& codecs);
    QString m3u8sAutoVideoTarget() const;
    void setM3u8sAutoVideoTarget(const QString& encoding);
    QString m3u8sAudioEncoding() const;
    void setM3u8sAudioEncoding(const QString& encoding);
    QString m3u8sVideoQuality() const;
    void setM3u8sVideoQuality(const QString& quality);
    QString iptvStreamPreference() const;
    void setIptvStreamPreference(const QString& preference);
    QString m3u8sContainerFormat() const;
    void setM3u8sContainerFormat(const QString& format);
    int m3u8sParallelJobs() const;
    void setM3u8sParallelJobs(int jobs);
    QString updateChannel() const;
    void setUpdateChannel(const QString& channel);
    bool automaticUpdateCheck() const;
    void setAutomaticUpdateCheck(bool enabled);
    QDateTime updateLastCheckedAt() const;
    void setUpdateLastCheckedAt(const QDateTime& value);
    QByteArray updateEtag() const;
    void setUpdateEtag(const QByteArray& value);
    QString updateLastVersion() const;
    void setUpdateLastVersion(const QString& value);

private:
    QString databasePath() const;
    std::expected<void, QString> ensureOpen();
    std::expected<void, QString> ensureColumn(const QString& table, const QString& column, const QString& definition);
    std::expected<void, QString> migrateSessionsTable();
    std::expected<void, QString> protectLegacySessionTokens();
    std::expected<void, QString> initializeSessionTokenCleanup();
    std::expected<void, QString> installSessionTokenCleanupTriggers();
    std::expected<void, QString> collectUnusedSessionCredentials();
    void discardUncommittedSessionCredential(const QString& reference);
    std::expected<void, QString> migrateDailyUsageStatsTable();
    std::expected<std::optional<UserSession>, QString> sessionFromQuery(QSqlQuery& query, TokenHint* hint = nullptr);

    QString m_connectionName;
    QString m_databasePathOverride;
    QSqlDatabase m_database;
    QSettings m_settings;
    OpenMode m_openMode;
    SessionTokenCipher::Protection m_tokenProtection;
};
