#pragma once

#include "models/ServerConfig.h"
#include "services/webdav/WebDavClient.h"

#include <QCache>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTemporaryFile>
#include <QUrl>

#include <deque>

class QNetworkReply;

class WebDavCoverCache final : public QObject {
    Q_OBJECT

public:
    explicit WebDavCoverCache(WebDavClient& client, QObject* parent = nullptr);
    ~WebDavCoverCache() override;

    void configure(const ServerConfig& server, const QString& password);
    void cancelPending();
    void clear();

    // Returns local file:// URL if cached immediately; otherwise queues bounded async fetch.
    QString requestCover(const QUrl& remoteImageUrl, const QUrl& parentDirectoryUrl = {});
    QString cachedCover(const QUrl& remoteImageUrl) const;
    QStringList cachedFolderCovers(const QUrl& folderUrl, int maxCount = 4) const;

signals:
    void coverReady(const QUrl& remoteImageUrl, const QString& localFileUrl);

private:
    struct PendingJob {
        QUrl remoteUrl;
        QUrl parentDirectoryUrl;
        QString cacheKey;
        quint64 generation { 0 };
    };

    void startNextJobs();

    WebDavClient& m_client;
    ServerConfig m_server;
    QString m_password;
    bool m_configured { false };
    quint64 m_generation { 0 };
    int m_activeJobs { 0 };
    std::deque<PendingJob> m_queue;
    QSet<QString> m_inFlight;
    QList<QPointer<QNetworkReply>> m_activeReplies;
    // Cost in KiB (minimum 256 KiB per file) -> max 64 MiB and at most 256 temporary files.
    QCache<QString, QTemporaryFile> m_cache { 64 * 1024 };
    // Directory canonical URL -> up to 4 cached child cover local URLs for folder collage.
    QHash<QString, QStringList> m_folderCovers;
};
