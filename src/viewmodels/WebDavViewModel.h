#pragma once

#include "models/ServerConfig.h"
#include "models/WebDavItem.h"
#include "services/webdav/WebDavCoverCache.h"
#include "services/webdav/WebDavLocalStore.h"
#include "services/webdav/WebDavMediaProbe.h"
#include "viewmodels/WebDavAudioQueueModel.h"
#include "viewmodels/WebDavItemListModel.h"

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <vector>

class WebDavViewModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString serviceId READ serviceId NOTIFY serviceChanged)
    Q_PROPERTY(QString serviceName READ serviceName NOTIFY serviceChanged)
    Q_PROPERTY(QString accountName READ accountName NOTIFY serviceChanged)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY locationChanged)
    Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY locationChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)
    Q_PROPERTY(QString section READ section WRITE setSection NOTIFY viewOptionsChanged)
    Q_PROPERTY(QString viewLayout READ viewLayout WRITE setViewLayout NOTIFY viewOptionsChanged)
    Q_PROPERTY(QString rowDensity READ rowDensity WRITE setRowDensity NOTIFY viewOptionsChanged)
    Q_PROPERTY(QString sortField READ sortField NOTIFY viewOptionsChanged)
    Q_PROPERTY(bool sortAscending READ sortAscending NOTIFY viewOptionsChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY viewOptionsChanged)
    Q_PROPERTY(bool directoryLoading READ directoryLoading NOTIFY loadingStateChanged)
    Q_PROPERTY(bool refreshing READ refreshing NOTIFY loadingStateChanged)
    Q_PROPERTY(bool hasLoadedOnce READ hasLoadedOnce NOTIFY loadingStateChanged)
    Q_PROPERTY(QString directoryError READ directoryError NOTIFY loadingStateChanged)
    Q_PROPERTY(bool playbackPreparing READ playbackPreparing NOTIFY playbackPreparingChanged)
    Q_PROPERTY(QString preparingPlaybackUrl READ preparingPlaybackUrl NOTIFY playbackPreparingChanged)
    Q_PROPERTY(QString preparingPlaybackTitle READ preparingPlaybackTitle NOTIFY playbackPreparingChanged)
    Q_PROPERTY(int navigationDirection READ navigationDirection NOTIFY locationChanged)
    Q_PROPERTY(bool hasQuota READ hasQuota NOTIFY quotaChanged)
    Q_PROPERTY(qint64 quotaAvailableBytes READ quotaAvailableBytes NOTIFY quotaChanged)
    Q_PROPERTY(qint64 quotaUsedBytes READ quotaUsedBytes NOTIFY quotaChanged)
    Q_PROPERTY(int folderCount READ folderCount NOTIFY countsChanged)
    Q_PROPERTY(int videoCount READ videoCount NOTIFY countsChanged)
    Q_PROPERTY(int audioCount READ audioCount NOTIFY countsChanged)
    Q_PROPERTY(int totalItemCount READ totalItemCount NOTIFY countsChanged)
    Q_PROPERTY(QString directoryCoverLocalUrl READ directoryCoverLocalUrl NOTIFY directoryArtworkChanged)
    Q_PROPERTY(QString directoryAlbumTitle READ directoryAlbumTitle NOTIFY directoryArtworkChanged)
    Q_PROPERTY(QString directoryArtistName READ directoryArtistName NOTIFY directoryArtworkChanged)
    Q_PROPERTY(WebDavItemListModel* items READ items CONSTANT)
    Q_PROPERTY(WebDavItemListModel* folders READ folders CONSTANT)
    Q_PROPERTY(WebDavItemListModel* files READ files CONSTANT)
    Q_PROPERTY(WebDavAudioQueueModel* audioQueue READ audioQueue CONSTANT)
    Q_PROPERTY(QString currentPlayingAudioUrl READ currentPlayingAudioUrl NOTIFY audioStateChanged)
    Q_PROPERTY(QVariantList continueWatching READ continueWatching NOTIFY continueWatchingChanged)
    Q_PROPERTY(QVariantList favorites READ favorites NOTIFY shortcutsChanged)
    Q_PROPERTY(QVariantList recentVisits READ recentVisits NOTIFY shortcutsChanged)
    Q_PROPERTY(bool detailsOpen READ detailsOpen NOTIFY detailsChanged)
    Q_PROPERTY(QVariantMap selectedItem READ selectedItem NOTIFY detailsChanged)
    Q_PROPERTY(double pendingRestoreScrollY READ pendingRestoreScrollY NOTIFY viewportRestoreRequested)
    Q_PROPERTY(QString pendingRestoreFocusUrl READ pendingRestoreFocusUrl NOTIFY viewportRestoreRequested)
    Q_PROPERTY(int viewportRestoreRevision READ viewportRestoreRevision NOTIFY viewportRestoreRequested)

public:
    struct Callbacks {
        std::function<void(const QUrl& directoryUrl, bool isRefresh)> loadDirectory;
        std::function<void(const WebDavItem& item, qint64 resumeSeconds)> openFile;
        std::function<void(const WebDavItem& item)> downloadItem;
        std::function<void(const WebDavItem& item)> exportTssl;
        std::function<void(const WebDavItem& item)> requestPreview;
        std::function<void(const WebDavItem& item, const QString& revision)> requestMediaProbe;
        std::function<void(std::vector<WebDavItem> tracks, int startIndex)> startAudioQueue;
        std::function<void(const QUrl& remoteUrl, const QString& title, qint64 resumeSeconds, bool encryptedHls)> playContinueWatching;
        std::function<void()> cancelPlaybackPrepare;
        std::function<void()> returnToServices;
    };

    explicit WebDavViewModel(WebDavClient& client,
                             WebDavItemListModel& primaryModel,
                             QObject* parent = nullptr);

    void setCallbacks(Callbacks callbacks);
    void setLocalStorePath(const QString& path);
    void setPrivacyMode(bool globalPrivacyMode);
    void setM3u8sVisibility(bool showIdentifier, bool showSourceFileName);

    // Service & directory lifecycle (driven by AppViewModel).
    void beginServiceSession(const ServerConfig& server, const QString& password, const QUrl& rootUrl);
    void endServiceSession();
    void onDirectoryRequestStarted(const QUrl& directoryUrl, bool isRefresh, int direction);
    void onDirectoryLoaded(const QUrl& directoryUrl, std::vector<WebDavItem> items);
    void onDirectoryLoadFailed(const QString& errorMessage);
    void onM3u8sMetadataResolved(const QUrl& url, const QString& identifierPreview, const QString& sourceFileName);
    void onMediaProbeResolved(const QUrl& url, const QString& revision,
                              const WebDavMediaProbeResult& result);
    void onQuotaLoaded(const WebDavQuota& quota);
    void setCurrentPlayingAudioUrl(const QUrl& url);
    void setPlaybackPreparing(bool preparing, const QUrl& url = {}, const QString& title = {});
    void cancelPendingCoverDownloads();
    void syncSectionFromLegacyDisplayMode(const QString& displayMode);

    // Progress & audio tag persistence hooks (called from AppViewModel WebDAV branch).
    void recordVideoProgress(const QString& serviceId,
                             const QUrl& remoteUrl,
                             const QString& title,
                             qint64 positionSeconds,
                             qint64 durationSeconds,
                             bool completed,
                             bool encryptedHls,
                             bool isPrivate);
    void recordAudioMetadata(const QString& serviceId,
                             const QUrl& remoteUrl,
                             const QString& title,
                             const QString& artist,
                             const QString& album,
                             qint64 durationSeconds);
    qint64 savedResumePositionFor(const QUrl& remoteUrl) const;
    void clearServiceLocalData(const QString& serviceId);

    // Property getters.
    QString serviceId() const { return m_server.id; }
    QString serviceName() const { return m_server.name; }
    QString accountName() const { return m_server.username; }
    QString currentPath() const;
    QVariantList breadcrumbs() const { return m_breadcrumbs; }
    bool canGoBack() const { return !m_backStack.empty(); }
    bool canGoForward() const { return !m_forwardStack.empty(); }
    QString section() const { return m_section; }
    QString viewLayout() const { return m_viewLayout; }
    QString rowDensity() const { return m_store.rowDensity(); }
    QString sortField() const { return m_sortField; }
    bool sortAscending() const { return m_sortAscending; }
    QString searchQuery() const { return m_searchQuery; }
    bool directoryLoading() const { return m_directoryLoading; }
    bool refreshing() const { return m_refreshing; }
    bool hasLoadedOnce() const { return m_hasLoadedOnce; }
    QString directoryError() const { return m_directoryError; }
    bool playbackPreparing() const { return m_playbackPreparing; }
    QString preparingPlaybackUrl() const { return m_preparingPlaybackUrl; }
    QString preparingPlaybackTitle() const { return m_preparingPlaybackTitle; }
    int navigationDirection() const { return m_navigationDirection; }
    bool hasQuota() const { return m_quota.isValid(); }
    qint64 quotaAvailableBytes() const { return m_quota.availableBytes; }
    qint64 quotaUsedBytes() const { return m_quota.usedBytes; }
    int folderCount() const { return m_folderCount; }
    int videoCount() const { return m_videoCount; }
    int audioCount() const { return m_audioCount; }
    int totalItemCount() const { return m_totalItemCount; }
    QString directoryCoverLocalUrl() const { return m_directoryCoverLocalUrl; }
    QString directoryAlbumTitle() const { return m_directoryAlbumTitle; }
    QString directoryArtistName() const { return m_directoryArtistName; }
    WebDavItemListModel* items() { return &m_primaryModel; }
    WebDavItemListModel* folders() { return &m_foldersModel; }
    WebDavItemListModel* files() { return &m_filesModel; }
    WebDavAudioQueueModel* audioQueue() { return &m_audioQueue; }
    QString currentPlayingAudioUrl() const { return m_currentPlayingAudioUrl; }
    QVariantList continueWatching() const { return m_continueWatching; }
    QVariantList favorites() const { return m_favorites; }
    QVariantList recentVisits() const { return m_recentVisits; }
    bool detailsOpen() const { return m_detailsOpen; }
    QVariantMap selectedItem() const { return m_selectedItem; }
    double pendingRestoreScrollY() const { return m_pendingRestoreScrollY; }
    QString pendingRestoreFocusUrl() const { return m_pendingRestoreFocusUrl; }
    int viewportRestoreRevision() const { return m_viewportRestoreRevision; }
    QUrl currentDirectoryUrl() const { return m_currentUrl; }

    // QML invokables.
    Q_INVOKABLE void setSection(const QString& section);
    Q_INVOKABLE void setViewLayout(const QString& layout);
    Q_INVOKABLE void setRowDensity(const QString& density);
    Q_INVOKABLE void setSort(const QString& field, bool ascending);
    Q_INVOKABLE void toggleSortField(const QString& field);
    Q_INVOKABLE void setSearchQuery(const QString& query);
    Q_INVOKABLE void clearSearch();

    Q_INVOKABLE void saveViewportState(double scrollY, const QString& focusedUrl = {});
    Q_INVOKABLE void navigateToBreadcrumb(int index);
    Q_INVOKABLE bool navigateToPath(const QString& pathText);
    Q_INVOKABLE bool goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void retryDirectoryLoad();
    Q_INVOKABLE void cancelPlaybackPreparation();

    Q_INVOKABLE void openItemByUrl(const QString& canonicalUrl);
    Q_INVOKABLE void downloadItemByUrl(const QString& canonicalUrl);
    Q_INVOKABLE void exportTsslByUrl(const QString& canonicalUrl);
    Q_INVOKABLE void requestPreviewByUrl(const QString& canonicalUrl);
    Q_INVOKABLE void requestMediaProbeByUrl(const QString& canonicalUrl);
    Q_INVOKABLE void requestCoverForUrl(const QString& remoteCoverUrl);
    Q_INVOKABLE QStringList folderCoverCollage(const QString& folderCanonicalUrl) const;

    Q_INVOKABLE void playContinueWatching(const QString& canonicalUrl);
    Q_INVOKABLE void playAudioByUrl(const QString& canonicalUrl);
    Q_INVOKABLE void playAllAudio(bool shuffle = false);

    Q_INVOKABLE void openDetailsByUrl(const QString& canonicalUrl);
    Q_INVOKABLE void closeDetails();
    Q_INVOKABLE void copyToClipboard(const QString& text) const;

    Q_INVOKABLE void toggleFavoriteByUrl(const QString& canonicalUrl);
    Q_INVOKABLE void removeFavoriteByUrl(const QString& canonicalUrl);
    Q_INVOKABLE void removeRecentVisitByUrl(const QString& canonicalUrl);
    Q_INVOKABLE void clearRecentVisits();
    Q_INVOKABLE void openShortcut(const QString& canonicalUrl, bool isDirectory);

signals:
    void serviceChanged();
    void locationChanged();
    void historyChanged();
    void viewOptionsChanged();
    void loadingStateChanged();
    void playbackPreparingChanged();
    void quotaChanged();
    void countsChanged();
    void directoryArtworkChanged();
    void audioStateChanged();
    void continueWatchingChanged();
    void shortcutsChanged();
    void detailsChanged();
    void viewportRestoreRequested();

private:
    struct NavEntry {
        QUrl url;
        double scrollY { 0.0 };
        QString focusedUrl;
    };

    bool includePrivateData() const;
    bool currentEntryIsPrivate() const;
    static QUrl ensureDirectoryUrl(QUrl url);
    static QString normalizedDirectoryPath(const QUrl& url);
    QString relativePathFromRoot(const QUrl& url) const;
    bool isWithinRoot(const QUrl& url) const;

    void applyModelSettings();
    void rebuildBreadcrumbs();
    void enrichItemsWithCoversAndStore(std::vector<WebDavItem>& items, const QUrl& directoryUrl);
    void refreshDirectoryArtwork(const std::vector<WebDavItem>& items, const QUrl& directoryUrl);
    void rebuildContinueWatching();
    void rebuildShortcuts();
    void refreshSelectedItemDetails();
    QVariantMap itemToDetailMap(const WebDavItem& item) const;

    WebDavClient& m_client;
    WebDavItemListModel& m_primaryModel;
    WebDavItemListModel m_foldersModel;
    WebDavItemListModel m_filesModel;
    WebDavAudioQueueModel m_audioQueue;
    WebDavCoverCache m_coverCache;
    WebDavLocalStore m_store;
    Callbacks m_callbacks;

    ServerConfig m_server;
    bool m_active { false };
    bool m_globalPrivacyMode { false };
    bool m_showM3u8sIdentifier { true };
    bool m_showM3u8sSourceFileName { true };

    QUrl m_rootUrl;
    QUrl m_currentUrl;
    QUrl m_pendingDirectoryUrl;
    QVariantList m_breadcrumbs;
    std::vector<NavEntry> m_backStack;
    std::vector<NavEntry> m_forwardStack;
    double m_currentScrollY { 0.0 };
    QString m_currentFocusedUrl;
    double m_pendingRestoreScrollY { -1.0 };
    QString m_pendingRestoreFocusUrl;
    int m_viewportRestoreRevision { 0 };
    int m_navigationDirection { 0 };

    QString m_section { QStringLiteral("all") };
    QString m_lastBrowsingSection { QStringLiteral("all") };
    QString m_viewLayout { QStringLiteral("list") };
    QString m_sortField { QStringLiteral("name") };
    bool m_sortAscending { true };
    QString m_searchQuery;

    bool m_directoryLoading { false };
    bool m_refreshing { false };
    bool m_hasLoadedOnce { false };
    QString m_directoryError;
    bool m_playbackPreparing { false };
    QString m_preparingPlaybackUrl;
    QString m_preparingPlaybackTitle;
    WebDavQuota m_quota;

    int m_folderCount { 0 };
    int m_videoCount { 0 };
    int m_audioCount { 0 };
    int m_totalItemCount { 0 };

    QUrl m_directoryCoverRemoteUrl;
    QString m_directoryCoverLocalUrl;
    QString m_directoryAlbumTitle;
    QString m_directoryArtistName;

    QString m_currentPlayingAudioUrl;
    QVariantList m_continueWatching;
    QVariantList m_favorites;
    QVariantList m_recentVisits;

    bool m_detailsOpen { false };
    QString m_selectedCanonicalUrl;
    QVariantMap m_selectedItem;
};
