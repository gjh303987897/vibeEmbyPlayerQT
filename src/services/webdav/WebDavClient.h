#pragma once

#include "models/ServerConfig.h"
#include "models/WebDavItem.h"
#include "network/NetworkError.h"

#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>

#include <expected>
#include <functional>
#include <memory>
#include <vector>

class QNetworkReply;

using WebDavListResult = std::expected<std::vector<WebDavItem>, NetworkError>;
using WebDavItemResult = std::expected<WebDavItem, NetworkError>;
using WebDavQuotaResult = std::expected<WebDavQuota, NetworkError>;
using WebDavBytesResult = std::expected<QByteArray, NetworkError>;
using WebDavVoidResult = std::expected<void, NetworkError>;

class WebDavClient final : public QObject {
    Q_OBJECT

public:
    explicit WebDavClient(QObject* parent = nullptr);
    void cancelRequests();
    enum class Mutation { Remove, Move, Copy };
    void mutate(const ServerConfig& server, const QString& password, Mutation operation,
                const QUrl& source, const QUrl& destination, bool overwrite,
                std::function<void(WebDavVoidResult)> callback);

    static std::expected<QUrl, QString> childDirectoryUrl(const QUrl& parentUrl, const QString& name);

    void preconnect(const QUrl& url, bool allowSelfSigned);
    void listDirectory(const ServerConfig& server,
                       const QString& password,
                       const QUrl& directoryUrl,
                       std::function<void(WebDavListResult)> callback);

    void statItem(const ServerConfig& server,
                  const QString& password,
                  const QUrl& itemUrl,
                  std::function<void(WebDavItemResult)> callback);

    void createDirectory(const ServerConfig& server,
                         const QString& password,
                         const QUrl& directoryUrl,
                         std::function<void(WebDavVoidResult)> callback);

    void fetchQuota(const ServerConfig& server,
                    const QString& password,
                    const QUrl& directoryUrl,
                    std::function<void(WebDavQuotaResult)> callback);

    QNetworkReply* fetchBoundedBytes(const ServerConfig& server,
                                     const QString& password,
                                     const QUrl& url,
                                     qint64 maxBytes,
                                     std::function<void(WebDavBytesResult)> callback);

signals:
    void quotaDiscovered(const QString& serviceId, const WebDavQuota& quota);
    void networkTrafficSample(const QString& serviceId,
                              const QString& serviceName,
                              const QString& serviceType,
                              qint64 bytesReceived,
                              qint64 bytesSent);

private:
    void configureRequest(QNetworkRequest& request,
                          const ServerConfig& server,
                          const QString& password) const;
    void wireReply(QNetworkReply* reply, const ServerConfig& server);
    static NetworkError replyError(QNetworkReply* reply);

    QNetworkAccessManager m_manager;
};
