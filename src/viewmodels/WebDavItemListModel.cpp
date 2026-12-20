#include "viewmodels/WebDavItemListModel.h"

#include <QString>
#include <QStringView>

#include <algorithm>
#include <iterator>

namespace {
int categorySortRank(const QString& category)
{
    if (category == QStringLiteral("folder")) return 0;
    if (category == QStringLiteral("video")) return 1;
    if (category == QStringLiteral("encrypted")) return 2;
    if (category == QStringLiteral("audio")) return 3;
    if (category == QStringLiteral("subtitle")) return 4;
    if (category == QStringLiteral("image")) return 5;
    return 6;
}

// Deterministic cross-platform natural comparison (independent of OS / POSIX C locale QCollator quirks).
int naturalCompare(QStringView left, QStringView right)
{
    qsizetype i = 0;
    qsizetype j = 0;
    const qsizetype leftLen = left.size();
    const qsizetype rightLen = right.size();

    while (i < leftLen && j < rightLen) {
        const QChar lc = left.at(i);
        const QChar rc = right.at(j);
        if (lc.isDigit() && rc.isDigit()) {
            const qsizetype leftStart = i;
            while (i < leftLen && left.at(i).isDigit()) ++i;
            const qsizetype rightStart = j;
            while (j < rightLen && right.at(j).isDigit()) ++j;

            qsizetype ls = leftStart;
            while (ls < i && left.at(ls).digitValue() == 0) ++ls;
            qsizetype rs = rightStart;
            while (rs < j && right.at(rs).digitValue() == 0) ++rs;

            const qsizetype leftDigits = i - ls;
            const qsizetype rightDigits = j - rs;
            if (leftDigits != rightDigits) {
                return leftDigits < rightDigits ? -1 : 1;
            }
            for (qsizetype k = 0; k < leftDigits; ++k) {
                const int lv = left.at(ls + k).digitValue();
                const int rv = right.at(rs + k).digitValue();
                if (lv != rv) {
                    return lv < rv ? -1 : 1;
                }
            }
            const qsizetype leftRawLen = i - leftStart;
            const qsizetype rightRawLen = j - rightStart;
            if (leftRawLen != rightRawLen) {
                return leftRawLen < rightRawLen ? -1 : 1;
            }
            continue;
        }

        const QChar lf = lc.toCaseFolded();
        const QChar rf = rc.toCaseFolded();
        if (lf != rf) {
            return lf < rf ? -1 : 1;
        }
        ++i;
        ++j;
    }

    if (i == leftLen && j == rightLen) {
        return 0;
    }
    return i == leftLen ? -1 : 1;
}
}

WebDavItemListModel::WebDavItemListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

QString WebDavItemListModel::canonicalUrlKey(const QUrl& url)
{
    return url.toString(QUrl::FullyEncoded);
}

int WebDavItemListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

int WebDavItemListModel::count() const
{
    return rowCount();
}

QString WebDavItemListModel::resolvedDisplayTitle(const WebDavItem& item) const
{
    if (item.encryptedHls && m_showM3u8sSourceFileName && !item.sourceFileName.isEmpty()) {
        return item.sourceFileName;
    }
    return item.name;
}

QVariant WebDavItemListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }

    const auto& item = m_items[static_cast<size_t>(index.row())];
    switch (role) {
    case NameRole:
        return item.name;
    case UrlRole:
        return item.url;
    case CanonicalUrlRole:
        return canonicalUrlKey(item.url);
    case RelativePathRole:
        return item.relativePath;
    case ContentTypeRole:
        return item.contentType;
    case LastModifiedRole:
        return item.lastModified;
    case LastModifiedEpochRole:
        return item.lastModifiedEpochMs;
    case SizeRole:
        return item.size;
    case DirectoryRole:
        return item.directory;
    case PlayableRole:
        return item.playable;
    case AudioPlayableRole:
        return item.audioPlayable;
    case EncryptedHlsRole:
        return item.encryptedHls;
    case CategoryRole:
        return item.category;
    case IdentifierPreviewRole:
        return m_showM3u8sIdentifier ? item.identifierPreview : QString {};
    case SourceFileNameRole:
        return m_showM3u8sSourceFileName ? item.sourceFileName : QString {};
    case M3u8sMetadataPendingRole:
        return item.encryptedHls && !item.m3u8sMetadataResolved;
    case DisplayTitleRole:
        return resolvedDisplayTitle(item);
    case CoverRemoteUrlRole:
        return item.coverRemoteUrl.isValid() ? canonicalUrlKey(item.coverRemoteUrl) : QString {};
    case CoverLocalUrlRole:
        return item.coverLocalUrl;
    case ResumePositionRole:
        return item.resumePositionSeconds;
    case KnownDurationRole:
        return item.knownDurationSeconds;
    case CompletedRole:
        return item.completed;
    case AudioTitleRole:
        return item.audioTitle;
    case AudioArtistRole:
        return item.audioArtist;
    case AudioAlbumRole:
        return item.audioAlbum;
    case MediaDurationRole:
        return item.mediaDurationSeconds;
    case VideoWidthRole:
        return item.videoWidth;
    case VideoHeightRole:
        return item.videoHeight;
    case VideoCodecRole:
        return item.videoCodec;
    case AudioCodecRole:
        return item.audioCodec;
    case MediaBitrateRole:
        return item.mediaBitrate;
    case HdrRole:
        return item.hdr;
    case AudioTrackCountRole:
        return item.audioTrackCount;
    case SubtitleTrackCountRole:
        return item.subtitleTrackCount;
    case MediaProbeStateRole:
        return item.mediaProbeState;
    case FavoriteRole:
        return item.favorite;
    default:
        return {};
    }
}

QHash<int, QByteArray> WebDavItemListModel::roleNames() const
{
    return {
        { NameRole, "name" },
        { UrlRole, "url" },
        { CanonicalUrlRole, "canonicalUrl" },
        { RelativePathRole, "relativePath" },
        { ContentTypeRole, "contentType" },
        { LastModifiedRole, "lastModified" },
        { LastModifiedEpochRole, "lastModifiedEpoch" },
        { SizeRole, "bytes" },
        { DirectoryRole, "directory" },
        { PlayableRole, "playable" },
        { AudioPlayableRole, "audioPlayable" },
        { EncryptedHlsRole, "encryptedHls" },
        { CategoryRole, "category" },
        { IdentifierPreviewRole, "identifierPreview" },
        { SourceFileNameRole, "sourceFileName" },
        { M3u8sMetadataPendingRole, "m3u8sMetadataPending" },
        { DisplayTitleRole, "displayTitle" },
        { CoverRemoteUrlRole, "coverRemoteUrl" },
        { CoverLocalUrlRole, "coverLocalUrl" },
        { ResumePositionRole, "resumePosition" },
        { KnownDurationRole, "knownDuration" },
        { CompletedRole, "completed" },
        { AudioTitleRole, "audioTitle" },
        { AudioArtistRole, "audioArtist" },
        { AudioAlbumRole, "audioAlbum" },
        { MediaDurationRole, "mediaDuration" },
        { VideoWidthRole, "videoWidth" },
        { VideoHeightRole, "videoHeight" },
        { VideoCodecRole, "videoCodec" },
        { AudioCodecRole, "audioCodec" },
        { MediaBitrateRole, "mediaBitrate" },
        { HdrRole, "hdr" },
        { AudioTrackCountRole, "audioTrackCount" },
        { SubtitleTrackCountRole, "subtitleTrackCount" },
        { MediaProbeStateRole, "mediaProbeState" },
        { FavoriteRole, "favorite" },
    };
}

void WebDavItemListModel::setItems(std::vector<WebDavItem> items)
{
    m_allItems = std::move(items);
    m_allUrlRows.clear();
    m_allUrlRows.reserve(static_cast<qsizetype>(m_allItems.size()));
    for (int row = 0; row < static_cast<int>(m_allItems.size()); ++row) {
        m_allUrlRows.insert(canonicalUrlKey(m_allItems[static_cast<size_t>(row)].url), row);
    }
    rebuildVisibleItems();
}

void WebDavItemListModel::setDisplayMode(const QString& mode)
{
    const auto normalized = mode.compare(QStringLiteral("video"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("video")
        : mode.compare(QStringLiteral("audio"), Qt::CaseInsensitive) == 0
            ? QStringLiteral("audio")
            : QStringLiteral("default");
    if (m_displayMode == normalized) {
        return;
    }
    m_displayMode = normalized;
    rebuildVisibleItems();
}

QString WebDavItemListModel::displayMode() const
{
    return m_displayMode;
}

void WebDavItemListModel::setVideoMode(bool enabled)
{
    setDisplayMode(enabled ? QStringLiteral("video") : QStringLiteral("default"));
}

bool WebDavItemListModel::videoMode() const
{
    return m_displayMode == QStringLiteral("video");
}

bool WebDavItemListModel::audioMode() const
{
    return m_displayMode == QStringLiteral("audio");
}

void WebDavItemListModel::setIncludeFoldersInAudio(bool include)
{
    if (m_includeFoldersInAudio == include) {
        return;
    }
    m_includeFoldersInAudio = include;
    if (m_displayMode == QStringLiteral("audio")) {
        rebuildVisibleItems();
    }
}

void WebDavItemListModel::setDirectoryFilter(DirectoryFilter filter)
{
    if (m_directoryFilter == filter) {
        return;
    }
    m_directoryFilter = filter;
    rebuildVisibleItems();
}

void WebDavItemListModel::setSearchQuery(const QString& query)
{
    const auto normalized = query.trimmed();
    if (m_searchQuery == normalized) {
        return;
    }
    m_searchQuery = normalized;
    rebuildVisibleItems();
}

QString WebDavItemListModel::searchQuery() const
{
    return m_searchQuery;
}

void WebDavItemListModel::setSortCriteria(const QString& field, bool ascending)
{
    const auto normalized = (field == QStringLiteral("modified") ||
                             field == QStringLiteral("size") ||
                             field == QStringLiteral("type"))
        ? field
        : QStringLiteral("name");
    if (m_sortField == normalized && m_sortAscending == ascending) {
        return;
    }
    m_sortField = normalized;
    m_sortAscending = ascending;
    rebuildVisibleItems();
}

QString WebDavItemListModel::sortField() const
{
    return m_sortField;
}

bool WebDavItemListModel::sortAscending() const
{
    return m_sortAscending;
}

void WebDavItemListModel::setM3u8sVisibility(bool showIdentifier, bool showSourceFileName)
{
    if (m_showM3u8sIdentifier == showIdentifier && m_showM3u8sSourceFileName == showSourceFileName) {
        return;
    }
    m_showM3u8sIdentifier = showIdentifier;
    m_showM3u8sSourceFileName = showSourceFileName;
    if (!m_searchQuery.isEmpty() || m_sortField == QStringLiteral("name")) {
        rebuildVisibleItems();
    } else if (rowCount() > 0) {
        emit dataChanged(index(0, 0), index(rowCount() - 1, 0),
                         { IdentifierPreviewRole, SourceFileNameRole, DisplayTitleRole });
    }
}

void WebDavItemListModel::configureView(const QString& displayMode,
                                        const QString& sortField,
                                        bool sortAscending,
                                        const QString& searchQuery,
                                        bool showIdentifier,
                                        bool showSourceFileName)
{
    const auto normalizedMode = displayMode.compare(QStringLiteral("video"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("video")
        : displayMode.compare(QStringLiteral("audio"), Qt::CaseInsensitive) == 0
            ? QStringLiteral("audio")
            : QStringLiteral("default");
    const auto normalizedSort = (sortField == QStringLiteral("modified") ||
                                 sortField == QStringLiteral("size") ||
                                 sortField == QStringLiteral("type"))
        ? sortField
        : QStringLiteral("name");
    const auto normalizedSearch = searchQuery.trimmed();

    const bool structureChanged = m_displayMode != normalizedMode ||
        m_sortField != normalizedSort ||
        m_sortAscending != sortAscending ||
        m_searchQuery != normalizedSearch;
    const bool visibilityChanged = m_showM3u8sIdentifier != showIdentifier ||
        m_showM3u8sSourceFileName != showSourceFileName;

    if (!structureChanged && !visibilityChanged) {
        return;
    }

    m_displayMode = normalizedMode;
    m_sortField = normalizedSort;
    m_sortAscending = sortAscending;
    m_searchQuery = normalizedSearch;
    m_showM3u8sIdentifier = showIdentifier;
    m_showM3u8sSourceFileName = showSourceFileName;

    if (structureChanged || !m_searchQuery.isEmpty() || m_sortField == QStringLiteral("name")) {
        rebuildVisibleItems();
    } else if (rowCount() > 0) {
        emit dataChanged(index(0, 0), index(rowCount() - 1, 0),
                         { IdentifierPreviewRole, SourceFileNameRole, DisplayTitleRole });
    }
}

bool WebDavItemListModel::matchesSectionAndFilter(const WebDavItem& item) const
{
    if (m_directoryFilter == DirectoryFilter::OnlyDirectories && !item.directory) {
        return false;
    }
    if (m_directoryFilter == DirectoryFilter::ExcludeDirectories && item.directory) {
        return false;
    }
    if (m_displayMode == QStringLiteral("video")) {
        return !item.directory && item.playable;
    }
    if (m_displayMode == QStringLiteral("audio")) {
        return !item.directory && item.audioPlayable;
    }
    return true;
}

bool WebDavItemListModel::matchesSearch(const WebDavItem& item) const
{
    if (m_searchQuery.isEmpty()) {
        return true;
    }
    if (item.name.contains(m_searchQuery, Qt::CaseInsensitive)) {
        return true;
    }
    if (item.encryptedHls) {
        if (m_showM3u8sSourceFileName && !item.sourceFileName.isEmpty() &&
            item.sourceFileName.contains(m_searchQuery, Qt::CaseInsensitive)) {
            return true;
        }
        if (m_showM3u8sIdentifier && !item.identifierPreview.isEmpty() &&
            item.identifierPreview.contains(m_searchQuery, Qt::CaseInsensitive)) {
            return true;
        }
    }
    if (item.audioPlayable) {
        if (!item.audioTitle.isEmpty() && item.audioTitle.contains(m_searchQuery, Qt::CaseInsensitive)) {
            return true;
        }
        if (!item.audioArtist.isEmpty() && item.audioArtist.contains(m_searchQuery, Qt::CaseInsensitive)) {
            return true;
        }
        if (!item.audioAlbum.isEmpty() && item.audioAlbum.contains(m_searchQuery, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

void WebDavItemListModel::rebuildVisibleItems()
{
    beginResetModel();
    m_items.clear();
    m_items.reserve(m_allItems.size());
    std::ranges::copy_if(m_allItems,
                         std::back_inserter(m_items),
                         [this](const WebDavItem& item) {
        return matchesSectionAndFilter(item) && matchesSearch(item);
    });

    std::ranges::sort(m_items, [this](const WebDavItem& left, const WebDavItem& right) {
        // Folders always stay ahead of files for predictable browsing.
        if (left.directory != right.directory) {
            return left.directory;
        }
        int cmp = 0;
        if (m_sortField == QStringLiteral("modified")) {
            const bool leftKnown = left.lastModifiedEpochMs >= 0;
            const bool rightKnown = right.lastModifiedEpochMs >= 0;
            if (leftKnown != rightKnown) {
                return leftKnown; // Unknown timestamps always sink to the bottom.
            }
            if (left.lastModifiedEpochMs < right.lastModifiedEpochMs) cmp = -1;
            else if (left.lastModifiedEpochMs > right.lastModifiedEpochMs) cmp = 1;
        } else if (m_sortField == QStringLiteral("size")) {
            const bool leftKnown = left.size >= 0;
            const bool rightKnown = right.size >= 0;
            if (leftKnown != rightKnown) {
                return leftKnown;
            }
            if (left.size < right.size) cmp = -1;
            else if (left.size > right.size) cmp = 1;
        } else if (m_sortField == QStringLiteral("type")) {
            const int leftRank = categorySortRank(left.category);
            const int rightRank = categorySortRank(right.category);
            if (leftRank != rightRank) {
                cmp = leftRank < rightRank ? -1 : 1;
            } else {
                const auto leftExt = left.name.section(QLatin1Char('.'), -1).toLower();
                const auto rightExt = right.name.section(QLatin1Char('.'), -1).toLower();
                cmp = naturalCompare(leftExt, rightExt);
            }
        }
        if (cmp == 0) {
            cmp = naturalCompare(resolvedDisplayTitle(left), resolvedDisplayTitle(right));
        }
        if (cmp == 0) {
            cmp = naturalCompare(left.name, right.name);
        }
        return m_sortAscending ? (cmp < 0) : (cmp > 0);
    });

    m_visibleUrlRows.clear();
    m_visibleUrlRows.reserve(static_cast<qsizetype>(m_items.size()));
    for (int row = 0; row < rowCount(); ++row) {
        m_visibleUrlRows.insert(canonicalUrlKey(m_items[static_cast<size_t>(row)].url), row);
    }
    endResetModel();
    emit countChanged();
}

void WebDavItemListModel::clear()
{
    setItems({});
}

void WebDavItemListModel::setM3u8sMetadata(const QUrl& url,
                                           QString identifierPreview,
                                           QString sourceFileName)
{
    const auto key = canonicalUrlKey(url);
    const int original = m_allUrlRows.value(key, -1);
    if (original < 0) return;
    auto& source = m_allItems[static_cast<size_t>(original)];
    source.identifierPreview = identifierPreview;
    source.sourceFileName = sourceFileName;
    source.m3u8sMetadataResolved = true;

    const int row = m_visibleUrlRows.value(key, -1);
    if (row >= 0) {
        auto& item = m_items[static_cast<size_t>(row)];
        item.identifierPreview = std::move(identifierPreview);
        item.sourceFileName = std::move(sourceFileName);
        item.m3u8sMetadataResolved = true;
        const auto changedIndex = index(row, 0);
        // Emitted even when both strings came back empty: that is the failed-read case,
        // and the pending flag still has to drop so the loading indicator disappears.
        emit dataChanged(changedIndex, changedIndex,
                         { IdentifierPreviewRole, SourceFileNameRole, M3u8sMetadataPendingRole, DisplayTitleRole });
    } else if (!m_searchQuery.isEmpty() && matchesSectionAndFilter(source) && matchesSearch(source)) {
        // An item that previously did not match search may match once its allowed metadata resolves.
        rebuildVisibleItems();
    }
}

void WebDavItemListModel::setCoverLocalUrl(const QUrl& remoteCoverUrl, const QString& localUrl)
{
    const auto remoteKey = canonicalUrlKey(remoteCoverUrl);
    if (remoteKey.isEmpty()) return;

    for (auto& item : m_allItems) {
        if (item.coverRemoteUrl.isValid() && canonicalUrlKey(item.coverRemoteUrl) == remoteKey) {
            item.coverLocalUrl = localUrl;
        }
    }
    for (int row = 0; row < rowCount(); ++row) {
        auto& item = m_items[static_cast<size_t>(row)];
        if (item.coverRemoteUrl.isValid() && canonicalUrlKey(item.coverRemoteUrl) == remoteKey) {
            if (item.coverLocalUrl != localUrl) {
                item.coverLocalUrl = localUrl;
                const auto changedIndex = index(row, 0);
                emit dataChanged(changedIndex, changedIndex, { CoverLocalUrlRole });
            }
        }
    }
}

void WebDavItemListModel::setFavorite(const QUrl& url, bool favorite)
{
    const auto key = canonicalUrlKey(url);
    const int original = m_allUrlRows.value(key, -1);
    if (original >= 0) {
        m_allItems[static_cast<size_t>(original)].favorite = favorite;
    }
    const int row = m_visibleUrlRows.value(key, -1);
    if (row >= 0 && m_items[static_cast<size_t>(row)].favorite != favorite) {
        m_items[static_cast<size_t>(row)].favorite = favorite;
        const auto changedIndex = index(row, 0);
        emit dataChanged(changedIndex, changedIndex, { FavoriteRole });
    }
}

void WebDavItemListModel::setPlaybackProgress(const QUrl& url,
                                              qint64 positionSeconds,
                                              qint64 durationSeconds,
                                              bool completed)
{
    const auto key = canonicalUrlKey(url);
    const int original = m_allUrlRows.value(key, -1);
    if (original >= 0) {
        auto& src = m_allItems[static_cast<size_t>(original)];
        src.resumePositionSeconds = positionSeconds;
        if (durationSeconds > 0) src.knownDurationSeconds = durationSeconds;
        src.completed = completed;
    }
    const int row = m_visibleUrlRows.value(key, -1);
    if (row >= 0) {
        auto& item = m_items[static_cast<size_t>(row)];
        item.resumePositionSeconds = positionSeconds;
        if (durationSeconds > 0) item.knownDurationSeconds = durationSeconds;
        item.completed = completed;
        const auto changedIndex = index(row, 0);
        emit dataChanged(changedIndex, changedIndex, { ResumePositionRole, KnownDurationRole, CompletedRole });
    }
}

void WebDavItemListModel::setAudioMetadata(const QUrl& url,
                                           const QString& title,
                                           const QString& artist,
                                           const QString& album,
                                           qint64 durationSeconds)
{
    const auto key = canonicalUrlKey(url);
    const int original = m_allUrlRows.value(key, -1);
    if (original >= 0) {
        auto& src = m_allItems[static_cast<size_t>(original)];
        if (!title.isEmpty()) src.audioTitle = title;
        if (!artist.isEmpty()) src.audioArtist = artist;
        if (!album.isEmpty()) src.audioAlbum = album;
        if (durationSeconds > 0) src.knownDurationSeconds = durationSeconds;
    }
    const int row = m_visibleUrlRows.value(key, -1);
    if (row >= 0) {
        auto& item = m_items[static_cast<size_t>(row)];
        if (!title.isEmpty()) item.audioTitle = title;
        if (!artist.isEmpty()) item.audioArtist = artist;
        if (!album.isEmpty()) item.audioAlbum = album;
        if (durationSeconds > 0) item.knownDurationSeconds = durationSeconds;
        const auto changedIndex = index(row, 0);
        emit dataChanged(changedIndex, changedIndex,
                         { AudioTitleRole, AudioArtistRole, AudioAlbumRole, KnownDurationRole });
    }
}

void WebDavItemListModel::setMediaMetadata(const QUrl& url, const QString& revision,
                                           qint64 durationSeconds, int width, int height,
                                           const QString& videoCodec, const QString& audioCodec,
                                           qint64 bitrate, bool hdr, int audioTrackCount,
                                           int subtitleTrackCount, const QString& state)
{
    const auto key = canonicalUrlKey(url);
    const int original = m_allUrlRows.value(key, -1);
    if (original >= 0) {
        auto& item = m_allItems[static_cast<size_t>(original)];
        item.mediaRevision = revision;
        item.mediaDurationSeconds = durationSeconds;
        item.videoWidth = width;
        item.videoHeight = height;
        item.videoCodec = videoCodec;
        item.audioCodec = audioCodec;
        item.mediaBitrate = bitrate;
        item.hdr = hdr;
        item.audioTrackCount = audioTrackCount;
        item.subtitleTrackCount = subtitleTrackCount;
        item.mediaProbeState = state;
    }
    const int row = m_visibleUrlRows.value(key, -1);
    if (row < 0) return;
    auto& item = m_items[static_cast<size_t>(row)];
    item.mediaRevision = revision;
    item.mediaDurationSeconds = durationSeconds;
    item.videoWidth = width;
    item.videoHeight = height;
    item.videoCodec = videoCodec;
    item.audioCodec = audioCodec;
    item.mediaBitrate = bitrate;
    item.hdr = hdr;
    item.audioTrackCount = audioTrackCount;
    item.subtitleTrackCount = subtitleTrackCount;
    item.mediaProbeState = state;
    const auto changedIndex = index(row, 0);
    emit dataChanged(changedIndex, changedIndex,
                     { MediaDurationRole, VideoWidthRole, VideoHeightRole, VideoCodecRole,
                       AudioCodecRole, MediaBitrateRole, HdrRole, AudioTrackCountRole,
                       SubtitleTrackCountRole, MediaProbeStateRole });
}

std::optional<WebDavItem> WebDavItemListModel::itemAt(int row) const
{
    if (row < 0 || row >= rowCount()) {
        return std::nullopt;
    }
    return m_items[static_cast<size_t>(row)];
}

std::optional<WebDavItem> WebDavItemListModel::itemByUrl(const QUrl& url) const
{
    const auto key = canonicalUrlKey(url);
    const int row = m_visibleUrlRows.value(key, -1);
    if (row >= 0) {
        return m_items[static_cast<size_t>(row)];
    }
    const int original = m_allUrlRows.value(key, -1);
    if (original >= 0) {
        return m_allItems[static_cast<size_t>(original)];
    }
    return std::nullopt;
}

int WebDavItemListModel::rowForUrl(const QUrl& url) const
{
    return m_visibleUrlRows.value(canonicalUrlKey(url), -1);
}
