#pragma once

#include "models/ServerConfig.h"
#include "services/webdav/TsslStore.h"
#include "services/encryptedhls/EncryptedHlsTarContainer.h"
#include "utils/NetworkTrafficCoalescer.h"

#include <QByteArray>
#include <QCache>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QTimer>
#include <QUrl>

#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <optional>

class QNetworkReply;
class QTcpSocket;

struct EncryptedHlsPreparedStream final {
    QUrl url;
    QString sessionId;
    QString displayName;
    // Empty for legacy TSSL v2; displayName then contains the package name.
    QString sourceFileName;
};

using EncryptedHlsPrepareResult = std::expected<EncryptedHlsPreparedStream, QString>;
using EncryptedHlsDigestResult = std::expected<QByteArray, QString>;
struct EncryptedHlsIdentifierPreview final {
    QString identifier;
    QString sourceFileName;
};

using EncryptedHlsIdentifierPreviewResult = std::expected<EncryptedHlsIdentifierPreview, QString>;

class EncryptedHlsPlaybackProxy final : public QObject {
    Q_OBJECT

public:
    explicit EncryptedHlsPlaybackProxy(TsslStore& store, QObject* parent = nullptr);

    void prepareStream(const ServerConfig& server,
                       const QString& password,
                       const QUrl& rootManifestUrl,
                       std::function<void(EncryptedHlsPrepareResult)> callback);
    void prepareLocalStream(const QString& rootManifestPath,
                            std::function<void(EncryptedHlsPrepareResult)> callback);
    void resolveRootDigest(const ServerConfig& server,
                           const QString& password,
                           const QUrl& rootManifestUrl,
                           std::function<void(EncryptedHlsDigestResult)> callback);
    void resolveIdentifierPreview(const ServerConfig& server,
                                  const QString& password,
                                  const QUrl& rootManifestUrl,
                                  std::function<void(EncryptedHlsIdentifierPreviewResult)> callback) {
        resolveIdentifierPreview(server, password, rootManifestUrl, QString {}, std::move(callback));
    }
    // A listing revision identifies the remote object. The length hint is only
    // used for local previews and never substitutes for playback verification.
    void resolveIdentifierPreview(const ServerConfig& server,
                                  const QString& password,
                                  const QUrl& rootManifestUrl,
                                  const QString& revision,
                                  std::function<void(EncryptedHlsIdentifierPreviewResult)> callback,
                                  qint64 listedLength = -1);
    void cancelPreviews();
    void invalidatePreviewCache();
    qint64 remoteBytesPerSecond(const QString& sessionId) const;
    void revoke(const QString& sessionId);
    // Used by the CLI host to stop an in-flight remote preparation before exit.
    void cancelNetworkRequests();

signals:
    void remoteSpeedChanged();
    // Consumers producing an output file must treat any rejected resource as
    // fatal: HLS demuxers can otherwise skip an unreadable segment.
    void streamFailed(const QString& sessionId, const QString& reason);
    void networkTrafficSample(const QString& serviceId,
                              const QString& serviceName,
                              const QString& serviceType,
                              qint64 bytesReceived,
                              qint64 bytesSent);

private:
    struct ResolvedPackage {
        QByteArray rootManifest;
        TsslPackage package;
        QString sourceFileName;
        std::optional<EncryptedHlsTarIndex> containerIndex;
    };

    struct RemoteRangeResult {
        QByteArray bytes;
        QByteArray etag;
        qint64 totalLength { 0 };
    };

    struct ContainerMetadata {
        std::shared_ptr<EncryptedHlsTarIndex> index;
        QByteArray manifest;
        QByteArray etag;
    };

    using PreviewCallback = std::function<void(EncryptedHlsIdentifierPreviewResult)>;
    struct PreviewJob {
        ServerConfig server;
        QString password;
        QUrl url;
        QByteArray key;
        qint64 listedLength;
        quint64 generation;
        bool cacheable;
        int attempt { 0 };
    };
    struct PreviewCacheEntry {
        QDateTime expiresAt;
        EncryptedHlsIdentifierPreview value;
    };

    void startNextPreviewJobs();
    void runPreviewJob(PreviewJob job);
    void resolvePreviewFromFullManifest(const PreviewJob& job, PreviewCallback done);
    void resolvePreviewFromContainerHead(const PreviewJob& job, PreviewCallback done);
    void fetchContainerMetadata(const ServerConfig& server, const QString& password, const QUrl& url,
                                std::optional<quint64> previewGeneration,
                                std::function<void(std::expected<ContainerMetadata, QString>)> done);
    void lookupLegacyName(QByteArray identifier, PreviewCallback done);

    using SegmentCallback = std::function<void(std::expected<QByteArray, QString>)>;
    struct Prefetch {
        QString sessionId;
        QString path;
        QPointer<QNetworkReply> reply;
        QByteArray bytes;
        SegmentCallback consumer;
    };
    void discardPrefetch();
    void prefetchNext(const QString& sessionId, const QString& path);
    void requestSegment(QTcpSocket* socket, const QString& sessionId, const QString& path,
                        const QUrl& url, bool allowPrefetch, SegmentCallback callback);

    struct Session {
        bool localSource { false };
        bool containerSource { false };
        ServerConfig server;
        QString password;
        QUrl remoteDirectoryUrl;
        QString localDirectoryPath;
        QString localManifestName;
        QString localContainerPath;
        QUrl remoteContainerUrl;
        QByteArray remoteContainerEtag;
        std::shared_ptr<qint64> received;
        qint64 bytesPerSecond { 0 };
        QHash<QString, QString> nextSegments;
        std::optional<EncryptedHlsTarIndex> containerIndex;
        QByteArray rootManifest;
        TsslPackage package;
    };

    void resolvePackage(const ServerConfig& server,
                        const QString& password,
                        const QUrl& rootManifestUrl,
                        std::function<void(std::expected<ResolvedPackage, QString>)> callback);
    static std::expected<ResolvedPackage, QString> resolvePackageBytes(QByteArray manifest,
                                                                       const TsslStore& store);
    void finishPreparingStream(ResolvedPackage resolved,
                               Session session,
                               QString fallbackDisplayName,
                               std::function<void(EncryptedHlsPrepareResult)> callback);
    QNetworkReply* fetchRemoteBytes(const ServerConfig& server,
                                    const QString& password,
                                    const QUrl& url,
                                    qint64 maximumBytes,
                                    const QByteArray& range,
                                    std::function<void(std::expected<QByteArray, QString>)> callback);
    QNetworkReply* fetchRemoteRange(const ServerConfig& server,
                                    const QString& password,
                                    const QUrl& url,
                                    qint64 start,
                                    qint64 end,
                                    qint64 maximumBytes,
                                    const QByteArray& expectedEtag,
                                    std::function<void(std::expected<RemoteRangeResult, QString>)> callback,
                                    std::shared_ptr<qint64> received = {});
    void fetchLocalBytes(const QString& path,
                         qint64 maximumBytes,
                         std::function<void(std::expected<QByteArray, QString>)> callback);
    QNetworkReply* fetchSessionBytes(const Session& session,
                                     const QUrl& sourceUrl,
                                     const QString& relativePath,
                                     qint64 maximumBytes,
                                     std::function<void(std::expected<QByteArray, QString>)> callback);
    bool ensureListening();
    void handlePendingConnection();
    void handleRequest(QTcpSocket* socket, const QByteArray& requestBytes);
    void serveManifest(QTcpSocket* socket,
                       const QString& sessionId,
                       const Session& session,
                       const QString& relativePath,
                       const QUrl& remoteUrl,
                       const QByteArray& method,
                       const QByteArray& expectedDigest);
    void serveSegment(QTcpSocket* socket,
                      const QString& sessionId,
                      const QString& relativePath,
                      const QUrl& remoteUrl,
                      const QByteArray& method,
                      const QHash<QByteArray, QByteArray>& requestHeaders,
                      const QByteArray& key);
    void serveResource(QTcpSocket* socket,
                       const QString& sessionId,
                       const Session& session,
                       const QString& relativePath,
                       const QUrl& remoteUrl,
                       const QByteArray& method,
                       const QHash<QByteArray, QByteArray>& requestHeaders,
                       const QByteArray& expectedDigest);
    void wireReply(QNetworkReply* reply, const ServerConfig& server);

    TsslStore& m_store;
    QTcpServer m_server;
    QNetworkAccessManager m_manager;
    NetworkTrafficCoalescer m_traffic;
    QHash<QString, Session> m_sessions;
    QTimer m_rateTimer;
    QElapsedTimer m_rateInterval;
    std::deque<PreviewJob> m_previewQueue;
    int m_activePreviewJobs { 0 };
    quint64 m_previewGeneration { 0 };
    quint64 m_storeGeneration { 0 };
    QHash<QByteArray, QList<PreviewCallback>> m_pendingPreviews;
    QCache<QByteArray, PreviewCacheEntry> m_previewCache { 4096 };
    std::optional<QHash<QByteArray, QString>> m_sourceFileNameIndex;
    QList<std::function<void()>> m_indexWaiters;
    std::shared_ptr<Prefetch> m_prefetch;
};
