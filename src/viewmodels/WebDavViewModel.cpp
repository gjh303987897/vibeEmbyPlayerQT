#include "viewmodels/WebDavViewModel.h"

#include "utils/AppLogger.h"

#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace {
QString defaultLayoutForSection(const QString& section)
{
    if (section == QStringLiteral("video")) {
        return QStringLiteral("grid");
    }
    return QStringLiteral("list");
}

QString modelModeForSection(const QString& section)
{
    if (section == QStringLiteral("video")) return QStringLiteral("video");
    if (section == QStringLiteral("audio")) return QStringLiteral("audio");
    return QStringLiteral("default");
}

bool isCoverImageExtension(const QString& ext)
{
    return ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg") ||
           ext == QStringLiteral("png") || ext == QStringLiteral("webp");
}

QString baseNameWithoutExtension(const QString& fileName)
{
    const auto dot = fileName.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? fileName.left(dot) : fileName;
}
}

WebDavViewModel::WebDavViewModel(WebDavClient& client,
                                 WebDavItemListModel& primaryModel,
                                 QObject* parent)
    : QObject(parent)
    , m_client(client)
    , m_primaryModel(primaryModel)
    , m_coverCache(client, this)
{
    m_foldersModel.setDirectoryFilter(WebDavItemListModel::DirectoryFilter::OnlyDirectories);
    m_filesModel.setDirectoryFilter(WebDavItemListModel::DirectoryFilter::ExcludeDirectories);

    connect(&m_coverCache, &WebDavCoverCache::coverReady, this,
            [this](const QUrl& remoteUrl, const QString& localUrl) {
        m_primaryModel.setCoverLocalUrl(remoteUrl, localUrl);
        m_foldersModel.setCoverLocalUrl(remoteUrl, localUrl);
        m_filesModel.setCoverLocalUrl(remoteUrl, localUrl);
        if (m_directoryCoverRemoteUrl.isValid() &&
            WebDavItemListModel::canonicalUrlKey(m_directoryCoverRemoteUrl) ==
                WebDavItemListModel::canonicalUrlKey(remoteUrl)) {
            if (m_directoryCoverLocalUrl != localUrl) {
                m_directoryCoverLocalUrl = localUrl;
                emit directoryArtworkChanged();
            }
        }
        rebuildContinueWatching();
        refreshSelectedItemDetails();
    });
}

void WebDavViewModel::setCallbacks(Callbacks callbacks)
{
    m_callbacks = std::move(callbacks);
}

void WebDavViewModel::setLocalStorePath(const QString& path)
{
    m_store.setStoragePath(path);
    m_store.load();
}

void WebDavViewModel::setPrivacyMode(bool globalPrivacyMode)
{
    if (m_globalPrivacyMode == globalPrivacyMode) {
        return;
    }
    m_globalPrivacyMode = globalPrivacyMode;
    if (m_active) {
        rebuildContinueWatching();
        rebuildShortcuts();
        // Re-apply favorite & progress visibility to loaded items.
        auto items = m_primaryModel.allItems();
        enrichItemsWithCoversAndStore(items, m_currentUrl);
        m_primaryModel.setItems(items);
        m_foldersModel.setItems(items);
        m_filesModel.setItems(std::move(items));
        refreshSelectedItemDetails();
    }
}

void WebDavViewModel::setM3u8sVisibility(bool showIdentifier, bool showSourceFileName)
{
    if (m_showM3u8sIdentifier == showIdentifier && m_showM3u8sSourceFileName == showSourceFileName) {
        return;
    }
    m_showM3u8sIdentifier = showIdentifier;
    m_showM3u8sSourceFileName = showSourceFileName;
    m_primaryModel.setM3u8sVisibility(showIdentifier, showSourceFileName);
    m_foldersModel.setM3u8sVisibility(showIdentifier, showSourceFileName);
    m_filesModel.setM3u8sVisibility(showIdentifier, showSourceFileName);
    refreshSelectedItemDetails();
}

bool WebDavViewModel::includePrivateData() const
{
    return m_globalPrivacyMode || m_server.privateMode;
}

bool WebDavViewModel::currentEntryIsPrivate() const
{
    return m_globalPrivacyMode || m_server.privateMode;
}

QUrl WebDavViewModel::ensureDirectoryUrl(QUrl url)
{
    if (url.isEmpty()) return url;
    auto path = url.path(QUrl::FullyEncoded);
    if (path.isEmpty()) {
        url.setPath(QStringLiteral("/"), QUrl::StrictMode);
    } else if (!path.endsWith(QLatin1Char('/'))) {
        path.append(QLatin1Char('/'));
        url.setPath(path, QUrl::StrictMode);
    }
    return url;
}

QString WebDavViewModel::normalizedDirectoryPath(const QUrl& url)
{
    auto path = url.path(QUrl::FullyDecoded);
    if (path.isEmpty()) return QStringLiteral("/");
    if (!path.startsWith(QLatin1Char('/'))) path.prepend(QLatin1Char('/'));
    while (path.size() > 1 && path.endsWith(QLatin1Char('/'))) {
        path.chop(1);
    }
    return path;
}

QString WebDavViewModel::relativePathFromRoot(const QUrl& url) const
{
    const auto rootPath = normalizedDirectoryPath(m_rootUrl);
    const auto targetPath = normalizedDirectoryPath(url);
    if (targetPath == rootPath) {
        return QStringLiteral("/");
    }
    if (rootPath == QStringLiteral("/")) {
        return targetPath;
    }
    if (targetPath.startsWith(rootPath + QLatin1Char('/'))) {
        return targetPath.mid(rootPath.size());
    }
    return targetPath;
}

bool WebDavViewModel::isWithinRoot(const QUrl& url) const
{
    if (!url.isValid() || !m_rootUrl.isValid()) return false;
    if (url.scheme().compare(m_rootUrl.scheme(), Qt::CaseInsensitive) != 0 ||
        url.host().compare(m_rootUrl.host(), Qt::CaseInsensitive) != 0 ||
        url.port(-1) != m_rootUrl.port(-1)) {
        return false;
    }
    const auto rootPath = normalizedDirectoryPath(m_rootUrl);
    const auto candidatePath = normalizedDirectoryPath(url);
    if (rootPath == QStringLiteral("/")) return true;
    return candidatePath == rootPath || candidatePath.startsWith(rootPath + QLatin1Char('/'));
}

void WebDavViewModel::beginServiceSession(const ServerConfig& server,
                                          const QString& password,
                                          const QUrl& rootUrl)
{
    m_store.load();
    m_coverCache.configure(server, password);
    m_server = server;
    m_active = true;
    m_rootUrl = ensureDirectoryUrl(rootUrl);
    m_currentUrl = m_rootUrl;
    m_pendingDirectoryUrl = m_rootUrl;
    m_backStack.clear();
    m_forwardStack.clear();
    m_currentScrollY = 0.0;
    m_currentFocusedUrl.clear();
    m_pendingRestoreScrollY = -1.0;
    m_pendingRestoreFocusUrl.clear();
    m_navigationDirection = 0;

    m_section = QStringLiteral("all");
    m_lastBrowsingSection = QStringLiteral("all");
    m_viewLayout = m_store.layoutFor(m_server.id, m_section, defaultLayoutForSection(m_section));
    m_sortField = m_store.sortFieldFor(m_server.id, m_section);
    m_sortAscending = m_store.sortAscendingFor(m_server.id, m_section);
    m_searchQuery.clear();

    m_directoryLoading = true;
    m_refreshing = false;
    m_hasLoadedOnce = false;
    m_directoryError.clear();
    m_playbackPreparing = false;
    m_preparingPlaybackUrl.clear();
    m_preparingPlaybackTitle.clear();
    m_quota = {};
    m_folderCount = 0;
    m_videoCount = 0;
    m_audioCount = 0;
    m_totalItemCount = 0;
    m_directoryCoverRemoteUrl = QUrl();
    m_directoryCoverLocalUrl.clear();
    m_directoryAlbumTitle.clear();
    m_directoryArtistName.clear();
    m_detailsOpen = false;
    m_selectedCanonicalUrl.clear();
    m_selectedItem.clear();

    m_foldersModel.clear();
    m_filesModel.clear();
    applyModelSettings();
    rebuildBreadcrumbs();
    rebuildContinueWatching();
    rebuildShortcuts();

    emit serviceChanged();
    emit locationChanged();
    emit historyChanged();
    emit viewOptionsChanged();
    emit loadingStateChanged();
    emit playbackPreparingChanged();
    emit quotaChanged();
    emit countsChanged();
    emit directoryArtworkChanged();
    emit detailsChanged();
}

void WebDavViewModel::endServiceSession()
{
    m_coverCache.clear();
    m_audioQueue.clear();
    m_foldersModel.clear();
    m_filesModel.clear();
    m_active = false;
    m_server = {};
    m_rootUrl = QUrl();
    m_currentUrl = QUrl();
    m_pendingDirectoryUrl = QUrl();
    m_breadcrumbs.clear();
    m_backStack.clear();
    m_forwardStack.clear();
    m_searchQuery.clear();
    m_directoryLoading = false;
    m_refreshing = false;
    m_hasLoadedOnce = false;
    m_directoryError.clear();
    m_playbackPreparing = false;
    m_preparingPlaybackUrl.clear();
    m_preparingPlaybackTitle.clear();
    m_quota = {};
    m_folderCount = 0;
    m_videoCount = 0;
    m_audioCount = 0;
    m_totalItemCount = 0;
    m_directoryCoverRemoteUrl = QUrl();
    m_directoryCoverLocalUrl.clear();
    m_directoryAlbumTitle.clear();
    m_directoryArtistName.clear();
    m_currentPlayingAudioUrl.clear();
    m_continueWatching.clear();
    m_favorites.clear();
    m_recentVisits.clear();
    m_detailsOpen = false;
    m_selectedCanonicalUrl.clear();
    m_selectedItem.clear();

    emit serviceChanged();
    emit locationChanged();
    emit historyChanged();
    emit viewOptionsChanged();
    emit loadingStateChanged();
    emit playbackPreparingChanged();
    emit quotaChanged();
    emit countsChanged();
    emit directoryArtworkChanged();
    emit audioStateChanged();
    emit continueWatchingChanged();
    emit shortcutsChanged();
    emit detailsChanged();
}

void WebDavViewModel::onDirectoryRequestStarted(const QUrl& directoryUrl, bool isRefresh, int direction)
{
    m_pendingDirectoryUrl = ensureDirectoryUrl(directoryUrl);
    m_navigationDirection = direction;
    m_directoryError.clear();
    if (isRefresh && m_hasLoadedOnce) {
        m_refreshing = true;
        m_directoryLoading = false;
    } else {
        m_directoryLoading = true;
        m_refreshing = false;
    }
    emit loadingStateChanged();
}

void WebDavViewModel::onDirectoryLoaded(const QUrl& directoryUrl, std::vector<WebDavItem> items)
{
    m_coverCache.cancelPending();
    const auto normalizedDir = ensureDirectoryUrl(directoryUrl);
    const bool directoryChanged = normalizedDir != m_currentUrl;
    m_currentUrl = normalizedDir;
    m_pendingDirectoryUrl = normalizedDir;
    m_directoryLoading = false;
    m_refreshing = false;
    m_hasLoadedOnce = true;
    m_directoryError.clear();

    if (directoryChanged) {
        m_searchQuery.clear();
        m_detailsOpen = false;
        m_selectedCanonicalUrl.clear();
        m_selectedItem.clear();
        emit detailsChanged();
        emit viewOptionsChanged();
    }

    enrichItemsWithCoversAndStore(items, m_currentUrl);

    m_totalItemCount = static_cast<int>(items.size());
    m_folderCount = 0;
    m_videoCount = 0;
    m_audioCount = 0;
    for (const auto& item : items) {
        if (item.directory) ++m_folderCount;
        else if (item.playable) ++m_videoCount;
        else if (item.audioPlayable) ++m_audioCount;
    }

    refreshDirectoryArtwork(items, m_currentUrl);

    applyModelSettings();
    m_primaryModel.setItems(items);
    m_foldersModel.setItems(items);
    m_filesModel.setItems(std::move(items));
    rebuildBreadcrumbs();
    refreshSelectedItemDetails();

    emit loadingStateChanged();
    emit locationChanged();
    emit historyChanged();
    emit countsChanged();

    if (m_pendingRestoreScrollY >= 0.0 || !m_pendingRestoreFocusUrl.isEmpty() || directoryChanged) {
        if (m_pendingRestoreScrollY < 0.0 && directoryChanged) {
            m_pendingRestoreScrollY = 0.0;
        }
        ++m_viewportRestoreRevision;
        emit viewportRestoreRequested();
    }
}

void WebDavViewModel::onDirectoryLoadFailed(const QString& errorMessage)
{
    m_directoryLoading = false;
    m_refreshing = false;
    m_directoryError = errorMessage;
    emit loadingStateChanged();
}

void WebDavViewModel::onM3u8sMetadataResolved(const QUrl& url,
                                              const QString& identifierPreview,
                                              const QString& sourceFileName)
{
    m_primaryModel.setM3u8sMetadata(url, identifierPreview, sourceFileName);
    m_foldersModel.setM3u8sMetadata(url, identifierPreview, sourceFileName);
    m_filesModel.setM3u8sMetadata(url, identifierPreview, sourceFileName);
    if (m_detailsOpen && WebDavItemListModel::canonicalUrlKey(url) == m_selectedCanonicalUrl) {
        refreshSelectedItemDetails();
    }
}

void WebDavViewModel::onMediaProbeResolved(const QUrl& url, const QString& revision,
                                           const WebDavMediaProbeResult& result)
{
    const auto key = WebDavItemListModel::canonicalUrlKey(url);
    if (key.isEmpty()) return;
    WebDavMediaMetaRecord record;
    record.canonicalUrl = key;
    record.revision = revision;
    record.durationSeconds = result.durationSeconds;
    record.width = result.width;
    record.height = result.height;
    record.videoCodec = result.videoCodec;
    record.audioCodec = result.audioCodec;
    record.bitrate = result.bitrate;
    record.hdr = result.hdr;
    record.audioTrackCount = result.audioTrackCount;
    record.subtitleTrackCount = result.subtitleTrackCount;
    record.state = result.state;
    m_store.upsertMediaMeta(m_server.id, record);
    m_primaryModel.setMediaMetadata(url, revision, result.durationSeconds, result.width,
                                    result.height, result.videoCodec, result.audioCodec,
                                    result.bitrate, result.hdr, result.audioTrackCount,
                                    result.subtitleTrackCount, result.state);
    m_foldersModel.setMediaMetadata(url, revision, result.durationSeconds, result.width,
                                    result.height, result.videoCodec, result.audioCodec,
                                    result.bitrate, result.hdr, result.audioTrackCount,
                                    result.subtitleTrackCount, result.state);
    m_filesModel.setMediaMetadata(url, revision, result.durationSeconds, result.width,
                                  result.height, result.videoCodec, result.audioCodec,
                                  result.bitrate, result.hdr, result.audioTrackCount,
                                  result.subtitleTrackCount, result.state);
    if (m_detailsOpen && key == m_selectedCanonicalUrl) refreshSelectedItemDetails();
}

void WebDavViewModel::onQuotaLoaded(const WebDavQuota& quota)
{
    if (m_quota.availableBytes == quota.availableBytes && m_quota.usedBytes == quota.usedBytes) {
        return;
    }
    m_quota = quota;
    emit quotaChanged();
}

void WebDavViewModel::setCurrentPlayingAudioUrl(const QUrl& url)
{
    const auto key = url.isValid() ? WebDavItemListModel::canonicalUrlKey(url) : QString {};
    if (m_currentPlayingAudioUrl == key) {
        return;
    }
    m_currentPlayingAudioUrl = key;
    emit audioStateChanged();
}

void WebDavViewModel::setPlaybackPreparing(bool preparing, const QUrl& url, const QString& title)
{
    const auto key = preparing && url.isValid() ? WebDavItemListModel::canonicalUrlKey(url) : QString {};
    const auto cleanTitle = preparing ? title : QString {};
    if (m_playbackPreparing == preparing &&
        m_preparingPlaybackUrl == key &&
        m_preparingPlaybackTitle == cleanTitle) {
        return;
    }
    m_playbackPreparing = preparing;
    m_preparingPlaybackUrl = key;
    m_preparingPlaybackTitle = cleanTitle;
    emit playbackPreparingChanged();
}

void WebDavViewModel::cancelPendingCoverDownloads()
{
    m_coverCache.cancelPending();
}

void WebDavViewModel::cancelPlaybackPreparation()
{
    if (!m_playbackPreparing) {
        return;
    }
    if (m_callbacks.cancelPlaybackPrepare) {
        m_callbacks.cancelPlaybackPrepare();
    } else {
        setPlaybackPreparing(false);
    }
}

void WebDavViewModel::syncSectionFromLegacyDisplayMode(const QString& displayMode)
{
    const auto target = displayMode == QStringLiteral("video")
        ? QStringLiteral("video")
        : displayMode == QStringLiteral("audio")
            ? QStringLiteral("audio")
            : QStringLiteral("all");
    if (m_section == target) return;
    m_section = target;
    m_viewLayout = m_store.layoutFor(m_server.id, m_section, defaultLayoutForSection(m_section));
    m_sortField = m_store.sortFieldFor(m_server.id, m_section);
    m_sortAscending = m_store.sortAscendingFor(m_server.id, m_section);
    applyModelSettings();
    emit viewOptionsChanged();
}

void WebDavViewModel::recordVideoProgress(const QString& serviceId,
                                          const QUrl& remoteUrl,
                                          const QString& title,
                                          qint64 positionSeconds,
                                          qint64 durationSeconds,
                                          bool completed,
                                          bool encryptedHls,
                                          bool isPrivate)
{
    if (serviceId.isEmpty() || !remoteUrl.isValid()) return;
    const auto key = WebDavItemListModel::canonicalUrlKey(remoteUrl);
    WebDavProgressRecord record;
    record.canonicalUrl = key;
    record.title = title;
    record.relativePath = m_active && serviceId == m_server.id ? relativePathFromRoot(remoteUrl) : remoteUrl.path(QUrl::FullyDecoded);
    if (m_active && serviceId == m_server.id) {
        if (const auto item = m_primaryModel.itemByUrl(remoteUrl); item && item->coverRemoteUrl.isValid()) {
            record.coverRemoteUrl = WebDavItemListModel::canonicalUrlKey(item->coverRemoteUrl);
        }
    }
    record.positionSeconds = std::max<qint64>(0, positionSeconds);
    record.durationSeconds = std::max<qint64>(0, durationSeconds);
    record.completed = completed || (durationSeconds > 0 && positionSeconds * 100 >= durationSeconds * 97);
    record.encryptedHls = encryptedHls;
    record.privacyMode = isPrivate;
    m_store.upsertProgress(serviceId, record);

    if (m_active && serviceId == m_server.id) {
        m_primaryModel.setPlaybackProgress(remoteUrl, record.positionSeconds, record.durationSeconds, record.completed);
        m_filesModel.setPlaybackProgress(remoteUrl, record.positionSeconds, record.durationSeconds, record.completed);
        rebuildContinueWatching();
        refreshSelectedItemDetails();
    }
}

void WebDavViewModel::recordAudioMetadata(const QString& serviceId,
                                          const QUrl& remoteUrl,
                                          const QString& title,
                                          const QString& artist,
                                          const QString& album,
                                          qint64 durationSeconds)
{
    if (serviceId.isEmpty() || !remoteUrl.isValid()) return;
    if (title.isEmpty() && artist.isEmpty() && album.isEmpty() && durationSeconds <= 0) return;

    const auto key = WebDavItemListModel::canonicalUrlKey(remoteUrl);
    auto existing = m_store.audioMetaFor(serviceId, key).value_or(WebDavAudioMetaRecord { .canonicalUrl = key });
    if (!title.isEmpty()) existing.title = title;
    if (!artist.isEmpty()) existing.artist = artist;
    if (!album.isEmpty()) existing.album = album;
    if (durationSeconds > 0) existing.durationSeconds = durationSeconds;
    m_store.upsertAudioMeta(serviceId, existing);

    if (m_active && serviceId == m_server.id) {
        m_primaryModel.setAudioMetadata(remoteUrl, existing.title, existing.artist, existing.album, existing.durationSeconds);
        m_filesModel.setAudioMetadata(remoteUrl, existing.title, existing.artist, existing.album, existing.durationSeconds);
        refreshSelectedItemDetails();
    }
}

qint64 WebDavViewModel::savedResumePositionFor(const QUrl& remoteUrl) const
{
    if (!m_active || !remoteUrl.isValid()) return 0;
    const auto rec = m_store.progressFor(m_server.id,
                                         WebDavItemListModel::canonicalUrlKey(remoteUrl),
                                         includePrivateData());
    if (!rec || rec->completed) return 0;
    return std::max<qint64>(0, rec->positionSeconds);
}

void WebDavViewModel::clearServiceLocalData(const QString& serviceId)
{
    m_store.clearServiceData(serviceId);
    if (m_active && m_server.id == serviceId) {
        rebuildContinueWatching();
        rebuildShortcuts();
    }
}

QString WebDavViewModel::currentPath() const
{
    return m_currentUrl.isValid() ? m_currentUrl.path(QUrl::FullyDecoded) : QString {};
}

void WebDavViewModel::applyModelSettings()
{
    const auto mode = modelModeForSection(m_section);
    m_primaryModel.configureView(mode, m_sortField, m_sortAscending, m_searchQuery,
                                 m_showM3u8sIdentifier, m_showM3u8sSourceFileName);
    m_foldersModel.configureView(mode, m_sortField, m_sortAscending, m_searchQuery,
                                 m_showM3u8sIdentifier, m_showM3u8sSourceFileName);
    m_filesModel.configureView(mode, m_sortField, m_sortAscending, m_searchQuery,
                               m_showM3u8sIdentifier, m_showM3u8sSourceFileName);
}

void WebDavViewModel::setSection(const QString& section)
{
    const auto normalized = (section == QStringLiteral("video") ||
                             section == QStringLiteral("audio") ||
                             section == QStringLiteral("favorites") ||
                             section == QStringLiteral("recent") ||
                             section == QStringLiteral("transfers"))
        ? section
        : QStringLiteral("all");
    if (m_section == normalized) {
        return;
    }
    m_section = normalized;
    if (m_section == QStringLiteral("all") || m_section == QStringLiteral("video") || m_section == QStringLiteral("audio")) {
        m_lastBrowsingSection = m_section;
        m_viewLayout = m_store.layoutFor(m_server.id, m_section, defaultLayoutForSection(m_section));
        m_sortField = m_store.sortFieldFor(m_server.id, m_section);
        m_sortAscending = m_store.sortAscendingFor(m_server.id, m_section);
        applyModelSettings();
    } else if (m_section == QStringLiteral("favorites") || m_section == QStringLiteral("recent")) {
        rebuildShortcuts();
    }
    emit viewOptionsChanged();
}

void WebDavViewModel::setViewLayout(const QString& layout)
{
    const auto normalized = layout == QStringLiteral("grid") ? QStringLiteral("grid") : QStringLiteral("list");
    if (m_viewLayout == normalized) return;
    m_viewLayout = normalized;
    m_store.setLayoutFor(m_server.id, m_section, normalized);
    emit viewOptionsChanged();
}

void WebDavViewModel::setRowDensity(const QString& density)
{
    const auto normalized = density == QStringLiteral("compact")
        ? QStringLiteral("compact") : QStringLiteral("standard");
    if (m_store.rowDensity() == normalized) return;
    m_store.setRowDensity(normalized);
    emit viewOptionsChanged();
}

void WebDavViewModel::setSort(const QString& field, bool ascending)
{
    const auto normalized = (field == QStringLiteral("modified") ||
                             field == QStringLiteral("size") ||
                             field == QStringLiteral("type"))
        ? field : QStringLiteral("name");
    if (m_sortField == normalized && m_sortAscending == ascending) return;
    m_sortField = normalized;
    m_sortAscending = ascending;
    m_store.setSortFor(m_server.id, m_section, normalized, ascending);
    applyModelSettings();
    emit viewOptionsChanged();
}

void WebDavViewModel::toggleSortField(const QString& field)
{
    if (m_sortField == field) {
        setSort(field, !m_sortAscending);
    } else {
        setSort(field, field == QStringLiteral("name") || field == QStringLiteral("type"));
    }
}

void WebDavViewModel::setSearchQuery(const QString& query)
{
    if (m_searchQuery == query) return;
    m_searchQuery = query;
    m_primaryModel.setSearchQuery(query);
    m_foldersModel.setSearchQuery(query);
    m_filesModel.setSearchQuery(query);
    emit viewOptionsChanged();
}

void WebDavViewModel::clearSearch()
{
    setSearchQuery({});
}

void WebDavViewModel::saveViewportState(double scrollY, const QString& focusedUrl)
{
    m_currentScrollY = std::max(0.0, scrollY);
    if (!focusedUrl.isEmpty()) {
        m_currentFocusedUrl = focusedUrl;
    }
}

void WebDavViewModel::rebuildBreadcrumbs()
{
    m_breadcrumbs.clear();
    if (!m_rootUrl.isValid()) return;

    const auto rootPath = normalizedDirectoryPath(m_rootUrl);
    const auto currentPathStr = normalizedDirectoryPath(m_currentUrl);
    const auto rootLabel = m_server.name.isEmpty() ? QStringLiteral("WebDAV") : m_server.name;

    QStringList segments;
    if (currentPathStr != rootPath) {
        const auto rel = relativePathFromRoot(m_currentUrl);
        for (const auto& part : rel.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
            segments.append(part);
        }
    }

    QUrl runningUrl = m_rootUrl;
    m_breadcrumbs.append(QVariantMap {
        { QStringLiteral("label"), rootLabel },
        { QStringLiteral("url"), WebDavItemListModel::canonicalUrlKey(runningUrl) },
        { QStringLiteral("isRoot"), true },
        { QStringLiteral("isCurrent"), segments.isEmpty() },
        { QStringLiteral("index"), 0 },
    });

    for (int i = 0; i < segments.size(); ++i) {
        const auto next = WebDavClient::childDirectoryUrl(runningUrl, segments[i]);
        if (!next) break;
        runningUrl = *next;
        m_breadcrumbs.append(QVariantMap {
            { QStringLiteral("label"), segments[i] },
            { QStringLiteral("url"), WebDavItemListModel::canonicalUrlKey(runningUrl) },
            { QStringLiteral("isRoot"), false },
            { QStringLiteral("isCurrent"), i == segments.size() - 1 },
            { QStringLiteral("index"), i + 1 },
        });
    }
}

void WebDavViewModel::navigateToBreadcrumb(int index)
{
    if (index < 0 || index >= m_breadcrumbs.size()) return;
    const auto entry = m_breadcrumbs.at(index).toMap();
    const QUrl target(entry.value(QStringLiteral("url")).toString(), QUrl::StrictMode);
    if (!target.isValid() || ensureDirectoryUrl(target) == m_currentUrl) {
        return;
    }
    if (m_section == QStringLiteral("favorites") || m_section == QStringLiteral("recent")) {
        setSection(QStringLiteral("all"));
    }
    m_backStack.push_back(NavEntry {
        .url = m_currentUrl,
        .scrollY = m_currentScrollY,
        .focusedUrl = m_currentFocusedUrl,
    });
    m_forwardStack.clear();
    m_pendingRestoreScrollY = 0.0;
    m_pendingRestoreFocusUrl.clear();
    emit historyChanged();
    if (m_callbacks.loadDirectory) {
        onDirectoryRequestStarted(target, false, -1);
        m_callbacks.loadDirectory(ensureDirectoryUrl(target), false);
    }
}

bool WebDavViewModel::navigateToPath(const QString& pathText)
{
    if (!m_active || !m_rootUrl.isValid()) return false;
    auto trimmed = pathText.trimmed();
    if (trimmed.isEmpty() || trimmed == QStringLiteral("/")) {
        navigateToBreadcrumb(0);
        return true;
    }
    if (trimmed.contains(QStringLiteral(".."))) {
        return false;
    }
    // Resolve relative to service root so users cannot escape configured baseUrl.
    QUrl target = m_rootUrl;
    const auto rootPath = normalizedDirectoryPath(m_rootUrl);
    if (rootPath != QStringLiteral("/") && trimmed.startsWith(rootPath)) {
        trimmed = trimmed.mid(rootPath.size());
    }
    for (const auto& segment : trimmed.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        const auto next = WebDavClient::childDirectoryUrl(target, segment);
        if (!next) return false;
        target = *next;
    }
    if (!isWithinRoot(target)) return false;
    if (ensureDirectoryUrl(target) == m_currentUrl) return true;

    m_backStack.push_back(NavEntry {
        .url = m_currentUrl,
        .scrollY = m_currentScrollY,
        .focusedUrl = m_currentFocusedUrl,
    });
    m_forwardStack.clear();
    m_pendingRestoreScrollY = 0.0;
    m_pendingRestoreFocusUrl.clear();
    emit historyChanged();
    if (m_callbacks.loadDirectory) {
        onDirectoryRequestStarted(target, false, 1);
        m_callbacks.loadDirectory(ensureDirectoryUrl(target), false);
    }
    return true;
}

bool WebDavViewModel::goBack()
{
    if (m_section == QStringLiteral("transfers") ||
        m_section == QStringLiteral("favorites") ||
        m_section == QStringLiteral("recent")) {
        setSection(m_lastBrowsingSection);
        return true;
    }
    if (m_backStack.empty()) {
        return false;
    }
    const auto prev = m_backStack.back();
    m_backStack.pop_back();
    m_forwardStack.push_back(NavEntry {
        .url = m_currentUrl,
        .scrollY = m_currentScrollY,
        .focusedUrl = m_currentFocusedUrl,
    });
    m_pendingRestoreScrollY = prev.scrollY;
    m_pendingRestoreFocusUrl = prev.focusedUrl;
    emit historyChanged();
    if (m_callbacks.loadDirectory) {
        onDirectoryRequestStarted(prev.url, false, -1);
        m_callbacks.loadDirectory(ensureDirectoryUrl(prev.url), false);
    }
    return true;
}

void WebDavViewModel::goForward()
{
    if (m_forwardStack.empty()) {
        return;
    }
    const auto next = m_forwardStack.back();
    m_forwardStack.pop_back();
    m_backStack.push_back(NavEntry {
        .url = m_currentUrl,
        .scrollY = m_currentScrollY,
        .focusedUrl = m_currentFocusedUrl,
    });
    m_pendingRestoreScrollY = next.scrollY;
    m_pendingRestoreFocusUrl = next.focusedUrl;
    emit historyChanged();
    if (m_callbacks.loadDirectory) {
        onDirectoryRequestStarted(next.url, false, 1);
        m_callbacks.loadDirectory(ensureDirectoryUrl(next.url), false);
    }
}

void WebDavViewModel::retryDirectoryLoad()
{
    if (!m_active || !m_callbacks.loadDirectory) return;
    const auto target = m_pendingDirectoryUrl.isValid() ? m_pendingDirectoryUrl : m_currentUrl;
    if (!target.isValid()) return;
    onDirectoryRequestStarted(target, false, 0);
    m_callbacks.loadDirectory(ensureDirectoryUrl(target), false);
}

void WebDavViewModel::enrichItemsWithCoversAndStore(std::vector<WebDavItem>& items, const QUrl& directoryUrl)
{
    // Index same-directory images for zero-PROPFIND cover matching.
    QHash<QString, QUrl> stemToImage;
    QUrl fallbackDirectoryCover;
    static const QStringList directoryCoverNames {
        QStringLiteral("poster"), QStringLiteral("folder"), QStringLiteral("cover"), QStringLiteral("front")
    };
    int fallbackPriority = 999;

    for (const auto& item : items) {
        if (item.directory) continue;
        const auto ext = item.name.section(QLatin1Char('.'), -1).toLower();
        if (!isCoverImageExtension(ext)) continue;
        const auto stem = baseNameWithoutExtension(item.name).toLower();
        if (!stemToImage.contains(stem)) {
            stemToImage.insert(stem, item.url);
        }
        const int prio = directoryCoverNames.indexOf(stem);
        if (prio >= 0 && prio < fallbackPriority) {
            fallbackPriority = prio;
            fallbackDirectoryCover = item.url;
        }
    }

    const bool includePrivate = includePrivateData();
    for (auto& item : items) {
        const auto key = WebDavItemListModel::canonicalUrlKey(item.url);
        item.relativePath = relativePathFromRoot(item.url);
        item.favorite = m_store.isFavorite(m_server.id, key, includePrivate);

        if (item.playable) {
            const auto stem = baseNameWithoutExtension(item.name).toLower();
            if (stemToImage.contains(stem)) {
                item.coverRemoteUrl = stemToImage.value(stem);
            } else if (fallbackDirectoryCover.isValid()) {
                item.coverRemoteUrl = fallbackDirectoryCover;
            }
            if (item.coverRemoteUrl.isValid()) {
                item.coverLocalUrl = m_coverCache.cachedCover(item.coverRemoteUrl);
            }
            if (const auto progress = m_store.progressFor(m_server.id, key, includePrivate)) {
                item.resumePositionSeconds = progress->positionSeconds;
                item.knownDurationSeconds = progress->durationSeconds;
                item.completed = progress->completed;
            }
            const auto revision = item.etag + QLatin1Char('|') + item.lastModified + QLatin1Char('|')
                + QString::number(item.size);
            if (const auto media = m_store.mediaMetaFor(m_server.id, key, revision)) {
                item.mediaRevision = revision;
                item.mediaDurationSeconds = media->durationSeconds;
                item.videoWidth = media->width;
                item.videoHeight = media->height;
                item.videoCodec = media->videoCodec;
                item.audioCodec = media->audioCodec;
                item.mediaBitrate = media->bitrate;
                item.hdr = media->hdr;
                item.audioTrackCount = media->audioTrackCount;
                item.subtitleTrackCount = media->subtitleTrackCount;
                item.mediaProbeState = media->state;
            }
        } else if (item.audioPlayable) {
            const auto stem = baseNameWithoutExtension(item.name).toLower();
            if (stemToImage.contains(stem)) {
                item.coverRemoteUrl = stemToImage.value(stem);
            } else if (fallbackDirectoryCover.isValid()) {
                item.coverRemoteUrl = fallbackDirectoryCover;
            }
            if (item.coverRemoteUrl.isValid()) {
                item.coverLocalUrl = m_coverCache.cachedCover(item.coverRemoteUrl);
            }
            if (const auto meta = m_store.audioMetaFor(m_server.id, key)) {
                item.audioTitle = meta->title;
                item.audioArtist = meta->artist;
                item.audioAlbum = meta->album;
                item.knownDurationSeconds = meta->durationSeconds;
            }
        } else if (item.directory) {
            const auto covers = m_coverCache.cachedFolderCovers(ensureDirectoryUrl(item.url), 1);
            if (!covers.isEmpty()) {
                item.coverLocalUrl = covers.first();
            }
        }
    }
    Q_UNUSED(directoryUrl);
}

void WebDavViewModel::refreshDirectoryArtwork(const std::vector<WebDavItem>& items, const QUrl& directoryUrl)
{
    QUrl bestCover;
    static const QStringList preferred {
        QStringLiteral("cover"), QStringLiteral("folder"), QStringLiteral("front"), QStringLiteral("poster")
    };
    int bestPrio = 999;
    QSet<QString> albums;
    QSet<QString> artists;

    for (const auto& item : items) {
        if (item.directory) continue;
        const auto ext = item.name.section(QLatin1Char('.'), -1).toLower();
        if (isCoverImageExtension(ext)) {
            const auto stem = baseNameWithoutExtension(item.name).toLower();
            const int prio = preferred.indexOf(stem);
            if (prio >= 0 && prio < bestPrio) {
                bestPrio = prio;
                bestCover = item.url;
            }
        }
        if (item.audioPlayable) {
            if (!item.audioAlbum.isEmpty()) albums.insert(item.audioAlbum);
            if (!item.audioArtist.isEmpty()) artists.insert(item.audioArtist);
        }
    }

    m_directoryCoverRemoteUrl = bestCover;
    m_directoryCoverLocalUrl.clear();
    if (bestCover.isValid()) {
        m_directoryCoverLocalUrl = m_coverCache.requestCover(bestCover, directoryUrl);
    }

    if (albums.size() == 1) {
        m_directoryAlbumTitle = *albums.constBegin();
    } else {
        auto path = normalizedDirectoryPath(directoryUrl);
        m_directoryAlbumTitle = path == QStringLiteral("/")
            ? (m_server.name.isEmpty() ? QStringLiteral("WebDAV") : m_server.name)
            : path.section(QLatin1Char('/'), -1);
    }
    m_directoryArtistName = artists.size() == 1 ? *artists.constBegin() : QString {};
    emit directoryArtworkChanged();
}

void WebDavViewModel::rebuildContinueWatching()
{
    m_continueWatching.clear();
    if (!m_active) {
        emit continueWatchingChanged();
        return;
    }
    const auto records = m_store.continueWatchingFor(m_server.id, includePrivateData(), 16);
    for (const auto& rec : records) {
        QString localCover;
        if (!rec.coverRemoteUrl.isEmpty()) {
            const QUrl coverUrl(rec.coverRemoteUrl, QUrl::StrictMode);
            localCover = m_coverCache.cachedCover(coverUrl);
            if (localCover.isEmpty() && coverUrl.isValid()) {
                localCover = m_coverCache.requestCover(coverUrl);
            }
        }
        const double ratio = rec.durationSeconds > 0
            ? std::clamp(static_cast<double>(rec.positionSeconds) / static_cast<double>(rec.durationSeconds), 0.0, 1.0)
            : 0.0;
        const qint64 remaining = rec.durationSeconds > rec.positionSeconds
            ? (rec.durationSeconds - rec.positionSeconds) : 0;
        m_continueWatching.append(QVariantMap {
            { QStringLiteral("canonicalUrl"), rec.canonicalUrl },
            { QStringLiteral("title"), rec.title },
            { QStringLiteral("relativePath"), rec.relativePath },
            { QStringLiteral("positionSeconds"), rec.positionSeconds },
            { QStringLiteral("durationSeconds"), rec.durationSeconds },
            { QStringLiteral("remainingSeconds"), remaining },
            { QStringLiteral("progressRatio"), ratio },
            { QStringLiteral("encryptedHls"), rec.encryptedHls },
            { QStringLiteral("coverLocalUrl"), localCover },
        });
    }
    emit continueWatchingChanged();
}

void WebDavViewModel::rebuildShortcuts()
{
    m_favorites.clear();
    m_recentVisits.clear();
    if (!m_active) {
        emit shortcutsChanged();
        return;
    }
    const bool includePrivate = includePrivateData();
    for (const auto& fav : m_store.favoritesFor(m_server.id, includePrivate)) {
        m_favorites.append(QVariantMap {
            { QStringLiteral("canonicalUrl"), fav.canonicalUrl },
            { QStringLiteral("name"), fav.name },
            { QStringLiteral("relativePath"), fav.relativePath },
            { QStringLiteral("category"), fav.category },
            { QStringLiteral("contentType"), fav.contentType },
            { QStringLiteral("bytes"), fav.size },
            { QStringLiteral("directory"), fav.directory },
            { QStringLiteral("encryptedHls"), fav.encryptedHls },
        });
    }
    for (const auto& rec : m_store.recentVisitsFor(m_server.id, includePrivate)) {
        m_recentVisits.append(QVariantMap {
            { QStringLiteral("canonicalUrl"), rec.canonicalUrl },
            { QStringLiteral("name"), rec.name },
            { QStringLiteral("relativePath"), rec.relativePath },
            { QStringLiteral("category"), rec.category },
            { QStringLiteral("contentType"), rec.contentType },
            { QStringLiteral("bytes"), rec.size },
            { QStringLiteral("directory"), rec.directory },
            { QStringLiteral("encryptedHls"), rec.encryptedHls },
        });
    }
    emit shortcutsChanged();
}

void WebDavViewModel::openItemByUrl(const QString& canonicalUrl)
{
    const QUrl url(canonicalUrl, QUrl::StrictMode);
    const auto item = m_primaryModel.itemByUrl(url);
    if (!item) return;

    // Record recent visit (Stage 4) for both directories and playable files.
    m_store.recordRecentVisit(m_server.id, WebDavShortcutRecord {
        .canonicalUrl = WebDavItemListModel::canonicalUrlKey(item->url),
        .name = item->name,
        .relativePath = item->relativePath,
        .category = item->category,
        .contentType = item->contentType,
        .size = item->size,
        .directory = item->directory,
        .encryptedHls = item->encryptedHls,
        .privacyMode = currentEntryIsPrivate(),
    });
    rebuildShortcuts();

    if (item->directory) {
        m_backStack.push_back(NavEntry {
            .url = m_currentUrl,
            .scrollY = m_currentScrollY,
            .focusedUrl = WebDavItemListModel::canonicalUrlKey(item->url),
        });
        m_forwardStack.clear();
        m_pendingRestoreScrollY = 0.0;
        m_pendingRestoreFocusUrl.clear();
        emit historyChanged();
        if (m_callbacks.loadDirectory) {
            onDirectoryRequestStarted(item->url, false, 1);
            m_callbacks.loadDirectory(ensureDirectoryUrl(item->url), false);
        }
        return;
    }

    if (item->audioPlayable) {
        playAudioByUrl(canonicalUrl);
        return;
    }

    if (item->playable && m_callbacks.openFile) {
        if (m_playbackPreparing && m_preparingPlaybackUrl == WebDavItemListModel::canonicalUrlKey(item->url)) {
            return;
        }
        const auto resumeSec = savedResumePositionFor(item->url);
        m_callbacks.openFile(*item, resumeSec);
    }
}

void WebDavViewModel::downloadItemByUrl(const QString& canonicalUrl)
{
    const QUrl url(canonicalUrl, QUrl::StrictMode);
    const auto item = m_primaryModel.itemByUrl(url);
    if (item && m_callbacks.downloadItem) {
        m_callbacks.downloadItem(*item);
    }
}

void WebDavViewModel::exportTsslByUrl(const QString& canonicalUrl)
{
    const QUrl url(canonicalUrl, QUrl::StrictMode);
    const auto item = m_primaryModel.itemByUrl(url);
    if (item && item->encryptedHls && m_callbacks.exportTssl) {
        m_callbacks.exportTssl(*item);
    }
}

void WebDavViewModel::requestPreviewByUrl(const QString& canonicalUrl)
{
    const QUrl url(canonicalUrl, QUrl::StrictMode);
    const auto item = m_primaryModel.itemByUrl(url);
    if (item && item->encryptedHls && !item->m3u8sMetadataResolved && m_callbacks.requestPreview) {
        m_callbacks.requestPreview(*item);
    }
}

void WebDavViewModel::requestMediaProbeByUrl(const QString& canonicalUrl)
{
    const QUrl url(canonicalUrl, QUrl::StrictMode);
    const auto item = m_primaryModel.itemByUrl(url);
    if (!item || !item->playable || !m_callbacks.requestMediaProbe) return;
    const auto revision = item->etag + QLatin1Char('|') + item->lastModified + QLatin1Char('|')
        + QString::number(item->size);
    if (item->mediaRevision == revision &&
        (item->mediaProbeState == QStringLiteral("ready") || item->mediaProbeState == QStringLiteral("failed") ||
         item->mediaProbeState == QStringLiteral("unavailable"))) return;
    if (const auto cached = m_store.mediaMetaFor(m_server.id,
                                                  WebDavItemListModel::canonicalUrlKey(item->url), revision)) {
        m_primaryModel.setMediaMetadata(url, revision, cached->durationSeconds, cached->width, cached->height,
                                        cached->videoCodec, cached->audioCodec, cached->bitrate, cached->hdr,
                                        cached->audioTrackCount, cached->subtitleTrackCount, cached->state);
        m_foldersModel.setMediaMetadata(url, revision, cached->durationSeconds, cached->width, cached->height,
                                        cached->videoCodec, cached->audioCodec, cached->bitrate, cached->hdr,
                                        cached->audioTrackCount, cached->subtitleTrackCount, cached->state);
        m_filesModel.setMediaMetadata(url, revision, cached->durationSeconds, cached->width, cached->height,
                                      cached->videoCodec, cached->audioCodec, cached->bitrate, cached->hdr,
                                      cached->audioTrackCount, cached->subtitleTrackCount, cached->state);
        return;
    }
    m_primaryModel.setMediaMetadata(url, revision, item->mediaDurationSeconds, item->videoWidth,
                                    item->videoHeight, item->videoCodec, item->audioCodec,
                                    item->mediaBitrate, item->hdr, item->audioTrackCount,
                                    item->subtitleTrackCount, QStringLiteral("pending"));
    m_foldersModel.setMediaMetadata(url, revision, item->mediaDurationSeconds, item->videoWidth,
                                    item->videoHeight, item->videoCodec, item->audioCodec,
                                    item->mediaBitrate, item->hdr, item->audioTrackCount,
                                    item->subtitleTrackCount, QStringLiteral("pending"));
    m_filesModel.setMediaMetadata(url, revision, item->mediaDurationSeconds, item->videoWidth,
                                  item->videoHeight, item->videoCodec, item->audioCodec,
                                  item->mediaBitrate, item->hdr, item->audioTrackCount,
                                  item->subtitleTrackCount, QStringLiteral("pending"));
    m_callbacks.requestMediaProbe(*item, revision);
}

void WebDavViewModel::requestCoverForUrl(const QString& remoteCoverUrl)
{
    if (remoteCoverUrl.isEmpty()) return;
    const QUrl url(remoteCoverUrl, QUrl::StrictMode);
    if (!url.isValid()) return;
    const auto local = m_coverCache.requestCover(url, m_currentUrl);
    if (!local.isEmpty()) {
        m_primaryModel.setCoverLocalUrl(url, local);
        m_foldersModel.setCoverLocalUrl(url, local);
        m_filesModel.setCoverLocalUrl(url, local);
    }
}

QStringList WebDavViewModel::folderCoverCollage(const QString& folderCanonicalUrl) const
{
    const QUrl url(folderCanonicalUrl, QUrl::StrictMode);
    if (!url.isValid()) return {};
    return m_coverCache.cachedFolderCovers(ensureDirectoryUrl(url), 4);
}

void WebDavViewModel::playContinueWatching(const QString& canonicalUrl)
{
    if (!m_active || !m_callbacks.playContinueWatching) return;
    if (m_playbackPreparing && m_preparingPlaybackUrl == canonicalUrl) return;
    const auto rec = m_store.progressFor(m_server.id, canonicalUrl, includePrivateData());
    if (!rec) return;
    const QUrl url(rec->canonicalUrl, QUrl::StrictMode);
    if (!isWithinRoot(url)) return;
    m_callbacks.playContinueWatching(url, rec->title, rec->completed ? 0 : rec->positionSeconds, rec->encryptedHls);
}

void WebDavViewModel::playAudioByUrl(const QString& canonicalUrl)
{
    if (!m_active || !m_callbacks.startAudioQueue) return;
    // Build queue from the current directory's visible audio order (decoupled from later browsing/sorting).
    std::vector<WebDavItem> tracks;
    const auto& source = m_primaryModel.visibleItems();
    tracks.reserve(source.size());
    int startIndex = -1;
    for (const auto& item : source) {
        if (!item.audioPlayable) continue;
        if (WebDavItemListModel::canonicalUrlKey(item.url) == canonicalUrl) {
            startIndex = static_cast<int>(tracks.size());
        }
        tracks.push_back(item);
    }
    if (startIndex < 0) {
        // Fall back to all directory audio items if current section filtered them out.
        tracks.clear();
        for (const auto& item : m_primaryModel.allItems()) {
            if (!item.audioPlayable) continue;
            if (WebDavItemListModel::canonicalUrlKey(item.url) == canonicalUrl) {
                startIndex = static_cast<int>(tracks.size());
            }
            tracks.push_back(item);
        }
    }
    if (tracks.empty() || startIndex < 0) return;
    m_audioQueue.setTracks(tracks);
    m_callbacks.startAudioQueue(std::move(tracks), startIndex);
}

void WebDavViewModel::playAllAudio(bool shuffle)
{
    if (!m_active || !m_callbacks.startAudioQueue) return;
    std::vector<WebDavItem> tracks;
    for (const auto& item : m_primaryModel.visibleItems()) {
        if (item.audioPlayable) tracks.push_back(item);
    }
    if (tracks.empty()) {
        for (const auto& item : m_primaryModel.allItems()) {
            if (item.audioPlayable) tracks.push_back(item);
        }
    }
    if (tracks.empty()) return;
    if (shuffle && tracks.size() > 1) {
        auto* rng = QRandomGenerator::global();
        for (size_t i = tracks.size() - 1; i > 0; --i) {
            const auto j = static_cast<size_t>(rng->bounded(static_cast<quint32>(i + 1)));
            std::swap(tracks[i], tracks[j]);
        }
    }
    m_audioQueue.setTracks(tracks);
    m_callbacks.startAudioQueue(std::move(tracks), 0);
}

QVariantMap WebDavViewModel::itemToDetailMap(const WebDavItem& item) const
{
    const auto displayTitle = (item.encryptedHls && m_showM3u8sSourceFileName && !item.sourceFileName.isEmpty())
        ? item.sourceFileName : item.name;
    return {
        { QStringLiteral("canonicalUrl"), WebDavItemListModel::canonicalUrlKey(item.url) },
        { QStringLiteral("name"), item.name },
        { QStringLiteral("displayTitle"), displayTitle },
        { QStringLiteral("relativePath"), item.relativePath },
        { QStringLiteral("category"), item.category },
        { QStringLiteral("contentType"), item.contentType },
        { QStringLiteral("bytes"), item.size },
        { QStringLiteral("lastModified"), item.lastModified },
        { QStringLiteral("lastModifiedEpoch"), item.lastModifiedEpochMs },
        { QStringLiteral("directory"), item.directory },
        { QStringLiteral("playable"), item.playable },
        { QStringLiteral("audioPlayable"), item.audioPlayable },
        { QStringLiteral("encryptedHls"), item.encryptedHls },
        { QStringLiteral("identifierPreview"), m_showM3u8sIdentifier ? item.identifierPreview : QString {} },
        { QStringLiteral("sourceFileName"), m_showM3u8sSourceFileName ? item.sourceFileName : QString {} },
        { QStringLiteral("m3u8sMetadataPending"), item.encryptedHls && !item.m3u8sMetadataResolved },
        { QStringLiteral("coverLocalUrl"), item.coverLocalUrl },
        { QStringLiteral("resumePosition"), item.resumePositionSeconds },
        { QStringLiteral("knownDuration"), item.knownDurationSeconds },
        { QStringLiteral("completed"), item.completed },
        { QStringLiteral("audioTitle"), item.audioTitle },
        { QStringLiteral("audioArtist"), item.audioArtist },
        { QStringLiteral("audioAlbum"), item.audioAlbum },
        { QStringLiteral("mediaDuration"), item.mediaDurationSeconds },
        { QStringLiteral("videoWidth"), item.videoWidth },
        { QStringLiteral("videoHeight"), item.videoHeight },
        { QStringLiteral("videoCodec"), item.videoCodec },
        { QStringLiteral("audioCodec"), item.audioCodec },
        { QStringLiteral("mediaBitrate"), item.mediaBitrate },
        { QStringLiteral("hdr"), item.hdr },
        { QStringLiteral("audioTrackCount"), item.audioTrackCount },
        { QStringLiteral("subtitleTrackCount"), item.subtitleTrackCount },
        { QStringLiteral("mediaProbeState"), item.mediaProbeState },
        { QStringLiteral("favorite"), item.favorite },
    };
}

void WebDavViewModel::openDetailsByUrl(const QString& canonicalUrl)
{
    const QUrl url(canonicalUrl, QUrl::StrictMode);
    const auto item = m_primaryModel.itemByUrl(url);
    if (!item) return;
    if (item->encryptedHls && !item->m3u8sMetadataResolved && m_callbacks.requestPreview) {
        m_callbacks.requestPreview(*item);
    }
    if (item->playable) requestMediaProbeByUrl(canonicalUrl);
    if (item->coverRemoteUrl.isValid() && item->coverLocalUrl.isEmpty()) {
        requestCoverForUrl(WebDavItemListModel::canonicalUrlKey(item->coverRemoteUrl));
    }
    m_selectedCanonicalUrl = WebDavItemListModel::canonicalUrlKey(item->url);
    m_selectedItem = itemToDetailMap(*item);
    m_detailsOpen = true;
    emit detailsChanged();
}

void WebDavViewModel::closeDetails()
{
    if (!m_detailsOpen) return;
    m_detailsOpen = false;
    emit detailsChanged();
}

void WebDavViewModel::refreshSelectedItemDetails()
{
    if (m_selectedCanonicalUrl.isEmpty()) return;
    const QUrl url(m_selectedCanonicalUrl, QUrl::StrictMode);
    if (const auto item = m_primaryModel.itemByUrl(url)) {
        m_selectedItem = itemToDetailMap(*item);
        emit detailsChanged();
    }
}

void WebDavViewModel::copyToClipboard(const QString& text) const
{
    if (text.isEmpty()) return;
    if (auto* clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(text);
    }
}

void WebDavViewModel::toggleFavoriteByUrl(const QString& canonicalUrl)
{
    if (!m_active) return;
    const QUrl url(canonicalUrl, QUrl::StrictMode);
    const auto item = m_primaryModel.itemByUrl(url);
    if (!item) {
        // Allow unfavoriting from the favorites section directly.
        removeFavoriteByUrl(canonicalUrl);
        return;
    }
    const bool nowFavorite = m_store.toggleFavorite(m_server.id, WebDavShortcutRecord {
        .canonicalUrl = WebDavItemListModel::canonicalUrlKey(item->url),
        .name = item->name,
        .relativePath = item->relativePath,
        .category = item->category,
        .contentType = item->contentType,
        .size = item->size,
        .directory = item->directory,
        .encryptedHls = item->encryptedHls,
        .privacyMode = currentEntryIsPrivate(),
    });
    m_primaryModel.setFavorite(item->url, nowFavorite);
    m_foldersModel.setFavorite(item->url, nowFavorite);
    m_filesModel.setFavorite(item->url, nowFavorite);
    rebuildShortcuts();
    refreshSelectedItemDetails();
}

void WebDavViewModel::removeFavoriteByUrl(const QString& canonicalUrl)
{
    if (!m_active || canonicalUrl.isEmpty()) return;
    m_store.removeFavorite(m_server.id, canonicalUrl);
    const QUrl url(canonicalUrl, QUrl::StrictMode);
    m_primaryModel.setFavorite(url, false);
    m_foldersModel.setFavorite(url, false);
    m_filesModel.setFavorite(url, false);
    rebuildShortcuts();
    refreshSelectedItemDetails();
}

void WebDavViewModel::removeRecentVisitByUrl(const QString& canonicalUrl)
{
    if (!m_active || canonicalUrl.isEmpty()) return;
    m_store.removeRecentVisit(m_server.id, canonicalUrl);
    rebuildShortcuts();
}

void WebDavViewModel::clearRecentVisits()
{
    if (!m_active) return;
    m_store.clearRecentVisits(m_server.id, includePrivateData());
    rebuildShortcuts();
}

void WebDavViewModel::openShortcut(const QString& canonicalUrl, bool isDirectory)
{
    if (!m_active) return;
    const QUrl url(canonicalUrl, QUrl::StrictMode);
    if (!isWithinRoot(url)) return;

    if (isDirectory) {
        if (m_section == QStringLiteral("favorites") || m_section == QStringLiteral("recent")) {
            setSection(QStringLiteral("all"));
        }
        m_backStack.push_back(NavEntry {
            .url = m_currentUrl,
            .scrollY = m_currentScrollY,
            .focusedUrl = m_currentFocusedUrl,
        });
        m_forwardStack.clear();
        m_pendingRestoreScrollY = 0.0;
        m_pendingRestoreFocusUrl.clear();
        emit historyChanged();
        if (m_callbacks.loadDirectory) {
            onDirectoryRequestStarted(url, false, 1);
            m_callbacks.loadDirectory(ensureDirectoryUrl(url), false);
        }
        return;
    }

    // If the file is already in the current directory, open it directly; otherwise open via parent directory or direct play.
    if (const auto item = m_primaryModel.itemByUrl(url)) {
        openItemByUrl(canonicalUrl);
        return;
    }

    // Check if playable video or audio by extension to open directly, otherwise navigate to its parent directory.
    const auto name = QUrl::fromPercentEncoding(url.path(QUrl::FullyEncoded).section(QLatin1Char('/'), -1).toUtf8());
    const auto ext = name.section(QLatin1Char('.'), -1).toLower();
    const bool isEncrypted = ext == QStringLiteral("m3u8s") || ext == QStringLiteral("m3u8sp");
    static const QSet<QString> videoExts {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"), QStringLiteral("mov"),
        QStringLiteral("webm"), QStringLiteral("ts"), QStringLiteral("m2ts"), QStringLiteral("flv"),
        QStringLiteral("wmv"), QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("m4v"),
        QStringLiteral("3gp"), QStringLiteral("ogv"), QStringLiteral("m3u8s"), QStringLiteral("m3u8sp")
    };
    if (videoExts.contains(ext) && m_callbacks.openFile) {
        WebDavItem synthetic;
        synthetic.name = name;
        synthetic.url = url;
        synthetic.relativePath = relativePathFromRoot(url);
        synthetic.playable = true;
        synthetic.encryptedHls = isEncrypted;
        synthetic.category = isEncrypted ? QStringLiteral("encrypted") : QStringLiteral("video");
        m_callbacks.openFile(synthetic, savedResumePositionFor(url));
        return;
    }

    // Navigate to parent directory for non-video files (including audio so full folder context loads).
    auto parentUrl = url;
    auto path = parentUrl.path(QUrl::FullyEncoded);
    const auto slash = path.lastIndexOf(QLatin1Char('/'));
    if (slash >= 0) {
        parentUrl.setPath(path.left(slash + 1), QUrl::StrictMode);
    }
    if (isWithinRoot(parentUrl) && m_callbacks.loadDirectory) {
        if (m_section == QStringLiteral("favorites") || m_section == QStringLiteral("recent")) {
            setSection(QStringLiteral("all"));
        }
        m_pendingRestoreScrollY = 0.0;
        m_pendingRestoreFocusUrl = canonicalUrl;
        onDirectoryRequestStarted(parentUrl, false, 1);
        m_callbacks.loadDirectory(ensureDirectoryUrl(parentUrl), false);
    }
}
