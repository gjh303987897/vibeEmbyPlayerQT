#pragma once

#include "models/WebDavItem.h"

#include <QAbstractListModel>
#include <QHash>
#include <QUrl>

#include <optional>
#include <vector>

class WebDavAudioQueueModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        UrlRole,
        CanonicalUrlRole,
        ContentTypeRole,
        SizeRole,
        AudioTitleRole,
        AudioArtistRole,
        AudioAlbumRole,
        KnownDurationRole,
        CoverLocalUrlRole,
    };

    explicit WebDavAudioQueueModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    int count() const;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setTracks(std::vector<WebDavItem> tracks);
    void clear();
    std::optional<WebDavItem> trackAt(int index) const;
    int indexOfUrl(const QUrl& url) const;
    const std::vector<WebDavItem>& tracks() const { return m_tracks; }

signals:
    void countChanged();

private:
    std::vector<WebDavItem> m_tracks;
    QHash<QString, int> m_urlIndex;
};
