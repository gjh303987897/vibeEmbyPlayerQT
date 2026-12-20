#pragma once

#include "models/WebDavItem.h"

#include <QAbstractListModel>
#include <QHash>
#include <QString>
#include <QUrl>

#include <optional>
#include <vector>

class WebDavItemListModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum class DirectoryFilter {
        All,
        OnlyDirectories,
        ExcludeDirectories,
    };

    enum Role {
        NameRole = Qt::UserRole + 1,
        UrlRole,
        CanonicalUrlRole,
        RelativePathRole,
        ContentTypeRole,
        LastModifiedRole,
        LastModifiedEpochRole,
        SizeRole,
        DirectoryRole,
        PlayableRole,
        AudioPlayableRole,
        EncryptedHlsRole,
        CategoryRole,
        IdentifierPreviewRole,
        SourceFileNameRole,
        M3u8sMetadataPendingRole,
        DisplayTitleRole,
        CoverRemoteUrlRole,
        CoverLocalUrlRole,
        ResumePositionRole,
        KnownDurationRole,
        CompletedRole,
        AudioTitleRole,
        AudioArtistRole,
        AudioAlbumRole,
        MediaDurationRole,
        VideoWidthRole,
        VideoHeightRole,
        VideoCodecRole,
        AudioCodecRole,
        MediaBitrateRole,
        HdrRole,
        AudioTrackCountRole,
        SubtitleTrackCountRole,
        MediaProbeStateRole,
        FavoriteRole,
    };

    explicit WebDavItemListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    int count() const;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setItems(std::vector<WebDavItem> items);
    void setDisplayMode(const QString& mode);
    QString displayMode() const;
    void setVideoMode(bool enabled);
    bool videoMode() const;
    bool audioMode() const;
    void setIncludeFoldersInAudio(bool include);
    void setDirectoryFilter(DirectoryFilter filter);
    void setSearchQuery(const QString& query);
    QString searchQuery() const;
    void setSortCriteria(const QString& field, bool ascending);
    QString sortField() const;
    bool sortAscending() const;
    void setM3u8sVisibility(bool showIdentifier, bool showSourceFileName);
    void configureView(const QString& displayMode,
                       const QString& sortField,
                       bool sortAscending,
                       const QString& searchQuery,
                       bool showIdentifier,
                       bool showSourceFileName);
    void clear();

    void setM3u8sMetadata(const QUrl& url, QString identifierPreview, QString sourceFileName);
    void setCoverLocalUrl(const QUrl& remoteCoverUrl, const QString& localUrl);
    void setFavorite(const QUrl& url, bool favorite);
    void setPlaybackProgress(const QUrl& url, qint64 positionSeconds, qint64 durationSeconds, bool completed);
    void setAudioMetadata(const QUrl& url, const QString& title, const QString& artist, const QString& album, qint64 durationSeconds);
    void setMediaMetadata(const QUrl& url, const QString& revision, qint64 durationSeconds,
                          int width, int height, const QString& videoCodec,
                          const QString& audioCodec, qint64 bitrate, bool hdr,
                          int audioTrackCount, int subtitleTrackCount, const QString& state);

    std::optional<WebDavItem> itemAt(int row) const;
    std::optional<WebDavItem> itemByUrl(const QUrl& url) const;
    int rowForUrl(const QUrl& url) const;
    const std::vector<WebDavItem>& visibleItems() const { return m_items; }
    const std::vector<WebDavItem>& allItems() const { return m_allItems; }

    static QString canonicalUrlKey(const QUrl& url);

signals:
    void countChanged();

private:
    bool matchesSectionAndFilter(const WebDavItem& item) const;
    bool matchesSearch(const WebDavItem& item) const;
    QString resolvedDisplayTitle(const WebDavItem& item) const;
    void rebuildVisibleItems();

    std::vector<WebDavItem> m_allItems;
    std::vector<WebDavItem> m_items;
    QHash<QString, int> m_allUrlRows;
    QHash<QString, int> m_visibleUrlRows;
    QString m_displayMode { QStringLiteral("default") };
    bool m_includeFoldersInAudio { false };
    DirectoryFilter m_directoryFilter { DirectoryFilter::All };
    QString m_searchQuery;
    QString m_sortField { QStringLiteral("name") };
    bool m_sortAscending { true };
    bool m_showM3u8sIdentifier { true };
    bool m_showM3u8sSourceFileName { true };
};
