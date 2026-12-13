#pragma once

#include "models/MediaItem.h"
#include "models/MediaLibrary.h"
#include "models/ServerConfig.h"
#include "models/UserSession.h"
#include "network/NetworkClient.h"
#include "services/media/MediaServiceClient.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QHash>
#include <QUrl>

#include <expected>
#include <vector>

class MediaServerClientBase : public MediaServiceClient {
    Q_OBJECT

public:
    explicit MediaServerClientBase(NetworkClient& networkClient, QObject* parent = nullptr);
    void fetchNextUp(const UserSession& session, const QString& seriesId, std::function<void(ItemResult)> callback) override;
    void setItemFlag(const UserSession& session, const QString& itemId, UserItemFlag flag,
                     bool enabled, FlagCallback callback) override;

protected:
    static QUrl makeUrl(const QString& baseUrl, const QString& path);
    static QString normalizeBaseUrl(QString baseUrl);
    static MediaLibrary parseLibrary(const QJsonObject& object, const QString& baseUrl, const QString& token);
    static MediaItem parseItem(const QJsonObject& object, const QString& baseUrl, const QString& token);
    static LibraryResult parseLibraries(const QByteArray& body, const QString& baseUrl, const QString& token);
    static ItemResult parseItems(const QByteArray& body, const QString& baseUrl, const QString& token);
    void parseLibrariesAsync(QByteArray body,
                                    QString baseUrl,
                                    QString token,
                                    std::function<void(LibraryResult)> callback);
    void parseItemsAsync(QByteArray body,
                                QString baseUrl,
                                QString token,
                                std::function<void(ItemResult)> callback);
    static std::expected<MediaItem, NetworkError> parseItemDetails(const QByteArray& body, const QString& baseUrl, const QString& token);
    static QString primaryImageUrl(const QString& baseUrl, const QString& itemId, const QString& imageTag, const QString& token, int width);
    static QString logoImageUrl(const QString& baseUrl, const QString& itemId, const QString& imageTag, const QString& token, int width);
    static QString backdropImageUrl(const QString& baseUrl,
                                    const QString& itemId,
                                    const QString& imageTag,
                                    const QString& token,
                                    int width,
                                    int index);
    static PlaybackUrlResult streamUrl(const UserSession& session,
                                       const MediaItem& item,
                                       const QString& mediaSourceId,
                                       const QString& playSessionId,
                                       int subtitleStreamIndex);
    void fetchPlaybackUrlWithScheme(const QString& authScheme,
                                    const UserSession& session,
                                    const MediaItem& item,
                                    PlaybackUrlCallback callback);
    void postPlaybackReport(const QString& authScheme, const UserSession& session, const QString& path, const PlaybackReport& report);
    static QHash<QByteArray, QByteArray> authHeaders(const QString& scheme, const QString& token = {});

    NetworkClient& m_networkClient;
};
