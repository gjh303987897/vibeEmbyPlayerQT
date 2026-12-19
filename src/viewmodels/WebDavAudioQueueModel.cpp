#include "viewmodels/WebDavAudioQueueModel.h"

#include "viewmodels/WebDavItemListModel.h"

WebDavAudioQueueModel::WebDavAudioQueueModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int WebDavAudioQueueModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_tracks.size());
}

int WebDavAudioQueueModel::count() const
{
    return rowCount();
}

QVariant WebDavAudioQueueModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    const auto& item = m_tracks[static_cast<size_t>(index.row())];
    switch (role) {
    case NameRole:
        return item.audioTitle.isEmpty() ? item.name : item.audioTitle;
    case UrlRole:
        return item.url;
    case CanonicalUrlRole:
        return WebDavItemListModel::canonicalUrlKey(item.url);
    case ContentTypeRole:
        return item.contentType;
    case SizeRole:
        return item.size;
    case AudioTitleRole:
        return item.audioTitle;
    case AudioArtistRole:
        return item.audioArtist;
    case AudioAlbumRole:
        return item.audioAlbum;
    case KnownDurationRole:
        return item.knownDurationSeconds;
    case CoverLocalUrlRole:
        return item.coverLocalUrl;
    default:
        return {};
    }
}

QHash<int, QByteArray> WebDavAudioQueueModel::roleNames() const
{
    return {
        { NameRole, "name" },
        { UrlRole, "url" },
        { CanonicalUrlRole, "canonicalUrl" },
        { ContentTypeRole, "contentType" },
        { SizeRole, "bytes" },
        { AudioTitleRole, "audioTitle" },
        { AudioArtistRole, "audioArtist" },
        { AudioAlbumRole, "audioAlbum" },
        { KnownDurationRole, "knownDuration" },
        { CoverLocalUrlRole, "coverLocalUrl" },
    };
}

void WebDavAudioQueueModel::setTracks(std::vector<WebDavItem> tracks)
{
    beginResetModel();
    m_tracks = std::move(tracks);
    m_urlIndex.clear();
    m_urlIndex.reserve(static_cast<qsizetype>(m_tracks.size()));
    for (int i = 0; i < static_cast<int>(m_tracks.size()); ++i) {
        m_urlIndex.insert(WebDavItemListModel::canonicalUrlKey(m_tracks[static_cast<size_t>(i)].url), i);
    }
    endResetModel();
    emit countChanged();
}

void WebDavAudioQueueModel::clear()
{
    if (m_tracks.empty()) return;
    setTracks({});
}

std::optional<WebDavItem> WebDavAudioQueueModel::trackAt(int index) const
{
    if (index < 0 || index >= rowCount()) {
        return std::nullopt;
    }
    return m_tracks[static_cast<size_t>(index)];
}

int WebDavAudioQueueModel::indexOfUrl(const QUrl& url) const
{
    return m_urlIndex.value(WebDavItemListModel::canonicalUrlKey(url), -1);
}
