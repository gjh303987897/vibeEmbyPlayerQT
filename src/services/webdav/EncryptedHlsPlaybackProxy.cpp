#include "services/webdav/EncryptedHlsPlaybackProxy.h"
#include "network/SelfSignedTlsPolicy.h"

#include "services/webdav/AesGcmDecryptor.h"
#include "services/webdav/HlsManifestValidator.h"
#include "utils/AppLogger.h"
#include "utils/NetworkTrafficCoalescer.h"

#include <QAuthenticator>
#include <QCryptographicHash>
#include <QDir>
#include <QFutureWatcher>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimer>
#include <QTemporaryFile>
#include <QUuid>
#include <QtConcurrentRun>

#include <algorithm>
#include <array>
#include <memory>
#include <ranges>

namespace {
constexpr qint64 requestTimeoutMs = 30000;
constexpr qint64 maximumManifestBytes = 4 * 1024 * 1024;
constexpr qint64 maximumEncryptedSegmentBytes = 512 * 1024 * 1024;
constexpr qint64 prefetchBudgetBytes = 64 * 1024 * 1024;
constexpr qint64 maximumResourceBytes = 128 * 1024 * 1024;
constexpr qsizetype maximumRequestHeaderBytes = 64 * 1024;
constexpr qint64 maximumSocketWriteBytes = 256 * 1024;
constexpr qint64 socketWriteChunkBytes = 64 * 1024;
// M3U8S metadata lives in the manifest head: the identifier line is a fixed
// 4096-character tag and the source-name line follows immediately after
// #EXTM3U, so a 16 KiB Range window always contains both. Used by the
// listing preview path to avoid downloading whole manifests. See the
// directory-browser metadata notes in VIBEDOCS/WebDAV.md.
constexpr qint64 m3u8sMetadataProbeBytes = 16 * 1024;

// Parses a manifest-head window into M3U8S metadata. Windows end on byte
// boundaries that the validator treats as line-safe; any truncation or
// malformed content returns an error so callers fall back to a full read.
std::expected<HlsManifestValidator::HeadMetadata, QString> parseManifestMetadataHead(QByteArrayView head)
{
    if (head.isEmpty()) {
        return std::unexpected(QStringLiteral("Remote M3U8S manifest is empty"));
    }
    return HlsManifestValidator::parseMetadataHead(head);
}

template<class Work, class Done>
void runBackground(QObject* owner, Work work, Done done)
{
    auto* watcher = new QFutureWatcher<std::invoke_result_t<Work>>(owner);
    QObject::connect(watcher, &QFutureWatcherBase::finished, watcher,
                     [watcher, done = std::move(done)]() mutable {
        watcher->deleteLater();
        done(watcher->future().takeResult());
    });
    watcher->setFuture(QtConcurrent::run(std::move(work)));
}

QString shortIdentifier(const QByteArray& identifier)
{
    return QString::fromLatin1(identifier.first(16)) + QStringLiteral("...") +
           QString::fromLatin1(identifier.last(12));
}

std::optional<EncryptedHlsIdentifierPreview> localContainerPreview(
    const TsslStore& store, const QByteArray& digest, qint64 length,
    const QByteArray& indexHash = {}, const HlsManifestValidator::HeadMetadata* head = nullptr)
{
    auto lookup = store.packageForRootDigest(digest);
    if (!lookup || !*lookup) return std::nullopt;
    const auto& package = **lookup;
    if (package.version != 4 || package.containerLength != length ||
        (!indexHash.isEmpty() && package.containerIndexSha256 != indexHash) ||
        (head && (package.identifier != head->identifier ||
                  package.encryptedSourceFileName != head->encryptedSourceFileName))) return std::nullopt;
    auto name = package.decryptedSourceFileName();
    if (!name || !*name) return std::nullopt;
    return EncryptedHlsIdentifierPreview { shortIdentifier(package.identifier), std::move(**name) };
}

// Use only validated playlist URIs registered in TSSL. TAR order is unrelated
// to playback order. Never speculate across a playlist boundary.
void recordSegmentOrder(QHash<QString, QString>& next, const TsslPackage& package,
                        const QByteArray& manifest, const QString& path = {})
{
    const auto base = path.left(path.lastIndexOf('/') + 1);
    QString previous;
    for (const auto& raw : manifest.split('\n')) {
        const auto line = raw.trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        const auto uri = QUrl::fromEncoded(line, QUrl::StrictMode);
        const auto current = QDir::cleanPath(base + uri.path(QUrl::FullyDecoded));
        if (!package.segmentKeys.contains(current)) {
            previous.clear();
            continue;
        }
        if (!previous.isEmpty() && previous != current) next.insert(previous, current);
        previous = current;
    }
}

QHash<QByteArray, QByteArray> parseHeaders(const QList<QByteArray>& lines)
{
    QHash<QByteArray, QByteArray> headers;
    for (qsizetype index = 1; index < lines.size(); ++index) {
        const auto colon = lines.at(index).indexOf(':');
        if (colon <= 0) {
            continue;
        }
        headers.insert(lines.at(index).left(colon).trimmed().toLower(),
                       lines.at(index).mid(colon + 1).trimmed());
    }
    return headers;
}

QByteArray reasonPhrase(int statusCode)
{
    switch (statusCode) {
    case 200: return QByteArrayLiteral("OK");
    case 206: return QByteArrayLiteral("Partial Content");
    case 400: return QByteArrayLiteral("Bad Request");
    case 403: return QByteArrayLiteral("Forbidden");
    case 404: return QByteArrayLiteral("Not Found");
    case 405: return QByteArrayLiteral("Method Not Allowed");
    case 408: return QByteArrayLiteral("Request Timeout");
    case 410: return QByteArrayLiteral("Gone");
    case 413: return QByteArrayLiteral("Content Too Large");
    case 416: return QByteArrayLiteral("Range Not Satisfiable");
    case 431: return QByteArrayLiteral("Request Header Fields Too Large");
    case 502: return QByteArrayLiteral("Bad Gateway");
    default: return QByteArrayLiteral("Internal Server Error");
    }
}

void writeError(QTcpSocket* socket, int statusCode)
{
    if (!socket || socket->state() == QAbstractSocket::UnconnectedState) {
        return;
    }
    const auto reason = reasonPhrase(statusCode);
    const auto body = QByteArray::number(statusCode) + ' ' + reason + '\n';
    socket->write("HTTP/1.1 " + QByteArray::number(statusCode) + ' ' + reason + "\r\n");
    socket->write("Content-Type: text/plain; charset=utf-8\r\n");
    socket->write("Content-Length: " + QByteArray::number(body.size()) + "\r\n");
    socket->write("Cache-Control: no-store\r\nConnection: close\r\n\r\n");
    socket->write(body);
    socket->disconnectFromHost();
}

std::expected<QPair<qint64, qint64>, QString> parseRange(const QByteArray& value, qint64 totalBytes)
{
    static const QRegularExpression pattern(QStringLiteral("^bytes=(\\d*)-(\\d*)$"));
    const auto match = pattern.match(QString::fromLatin1(value));
    if (!match.hasMatch() || totalBytes <= 0 ||
        (match.captured(1).isEmpty() && match.captured(2).isEmpty())) {
        return std::unexpected(QStringLiteral("Invalid byte range"));
    }

    bool startOk = false;
    bool endOk = false;
    qint64 start = match.captured(1).toLongLong(&startOk);
    qint64 end = match.captured(2).toLongLong(&endOk);
    if (match.captured(1).isEmpty()) {
        const auto suffixBytes = end;
        if (!endOk || suffixBytes <= 0) {
            return std::unexpected(QStringLiteral("Invalid byte range"));
        }
        start = std::max<qint64>(0, totalBytes - suffixBytes);
        end = totalBytes - 1;
    } else {
        if (!startOk || start < 0 || start >= totalBytes) {
            return std::unexpected(QStringLiteral("Invalid byte range"));
        }
        if (match.captured(2).isEmpty()) {
            end = totalBytes - 1;
        } else if (!endOk || end < start) {
            return std::unexpected(QStringLiteral("Invalid byte range"));
        } else {
            end = std::min(end, totalBytes - 1);
        }
    }
    return QPair<qint64, qint64> { start, end };
}

class VerifiedResponseWriter final : public QObject {
public:
    VerifiedResponseWriter(QTcpSocket* socket, QByteArray contents,
                           qint64 start, qint64 length, bool sensitive)
        : QObject(socket), m_socket(socket), m_contents(std::move(contents)),
          m_position(start), m_end(start + length), m_sensitive(sensitive)
    {
        connect(socket, &QTcpSocket::bytesWritten, this, [this]() { pump(); });
        connect(socket, &QTcpSocket::disconnected, this, [this]() {
            clear();
            deleteLater();
        });
    }

    ~VerifiedResponseWriter() override { clear(); }

    void pump()
    {
        if (m_complete || m_socket->state() != QAbstractSocket::ConnectedState) return;
        while (m_position < m_end) {
            const auto available = maximumSocketWriteBytes - m_socket->bytesToWrite();
            if (available <= 0) return;
            const auto count = std::min({ available, socketWriteChunkBytes, m_end - m_position });
            const auto written = m_socket->write(m_contents.constData() + m_position, count);
            if (written <= 0) {
                m_socket->abort();
                return;
            }
            m_position += written;
        }
        // Only the bounded socket queue still owns bytes after this point.
        m_complete = true;
        clear();
        m_socket->disconnectFromHost();
        deleteLater();
    }

private:
    void clear()
    {
        if (m_sensitive && !m_contents.isEmpty()) m_contents.fill('\0');
        QByteArray().swap(m_contents);
    }

    QTcpSocket* m_socket;
    QByteArray m_contents;
    qint64 m_position;
    qint64 m_end;
    bool m_sensitive;
    bool m_complete { false };
};

void writeVerifiedBytes(QTcpSocket* socket,
                        QByteArray contents,
                        const QByteArray& method,
                        const QByteArray& contentType,
                        const QHash<QByteArray, QByteArray>& requestHeaders,
                        bool sensitive = false)
{
    // HEAD, invalid ranges and disconnected clients also release plaintext.
    const auto clearSensitive = [&]() { if (sensitive) contents.fill('\0'); };
    if (!socket || socket->state() == QAbstractSocket::UnconnectedState) {
        clearSensitive();
        return;
    }

    qint64 start = 0;
    qint64 end = contents.size() - 1;
    auto statusCode = 200;
    if (requestHeaders.contains(QByteArrayLiteral("range"))) {
        auto range = parseRange(requestHeaders.value(QByteArrayLiteral("range")), contents.size());
        if (!range) {
            socket->write("HTTP/1.1 416 Range Not Satisfiable\r\n");
            socket->write("Content-Range: bytes */" + QByteArray::number(contents.size()) + "\r\n");
            socket->write("Content-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
            clearSensitive();
            return;
        }
        start = range->first;
        end = range->second;
        statusCode = 206;
    }

    const auto responseBytes = end >= start ? end - start + 1 : 0;
    socket->write("HTTP/1.1 " + QByteArray::number(statusCode) + ' ' + reasonPhrase(statusCode) + "\r\n");
    socket->write("Content-Type: " + contentType + "\r\n");
    socket->write("Content-Length: " + QByteArray::number(responseBytes) + "\r\n");
    socket->write("Accept-Ranges: bytes\r\nCache-Control: no-store\r\n");
    if (statusCode == 206) {
        socket->write("Content-Range: bytes " + QByteArray::number(start) + '-' + QByteArray::number(end) + '/' +
                      QByteArray::number(contents.size()) + "\r\n");
    }
    socket->write("Connection: close\r\n\r\n");
    if (method != QByteArrayLiteral("HEAD") && responseBytes > 0) {
        auto* writer = new VerifiedResponseWriter(socket, std::move(contents), start, responseBytes, sensitive);
        writer->pump();
        return;
    }
    clearSensitive();
    socket->disconnectFromHost();
}

QByteArray contentTypeForPath(const QString& path)
{
    const auto suffix = path.section(QLatin1Char('.'), -1).toLower();
    if (suffix == QStringLiteral("vtt") || suffix == QStringLiteral("webvtt")) {
        return QByteArrayLiteral("text/vtt; charset=utf-8");
    }
    if (suffix == QStringLiteral("aac")) {
        return QByteArrayLiteral("audio/aac");
    }
    if (suffix == QStringLiteral("m4s") || suffix == QStringLiteral("mp4")) {
        return QByteArrayLiteral("video/mp4");
    }
    return QByteArrayLiteral("application/octet-stream");
}

std::expected<QString, QString> normalizedRequestPath(const QString& path)
{
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\'))) {
        return std::unexpected(QStringLiteral("Invalid package path"));
    }
    const auto normalized = QDir::cleanPath(path);
    if (normalized != path || normalized == QStringLiteral("..") || normalized.startsWith(QStringLiteral("../")) ||
        QDir::isAbsolutePath(normalized)) {
        return std::unexpected(QStringLiteral("Package path escapes the root"));
    }
    return normalized;
}

QUrl remoteDirectoryFor(const QUrl& manifestUrl)
{
    auto directory = manifestUrl;
    auto path = directory.path(QUrl::FullyDecoded);
    path = path.left(path.lastIndexOf(QLatin1Char('/')) + 1);
    directory.setPath(path);
    directory.setQuery(QString {});
    directory.setFragment(QString {});
    return directory;
}

QString localManifestNameFor(const QUrl& manifestUrl)
{
    auto name = QFileInfo(manifestUrl.path(QUrl::FullyDecoded)).fileName();
    if (name.endsWith(QStringLiteral(".m3u8s"), Qt::CaseInsensitive)) {
        name.chop(1);
    }
    if (name.isEmpty() || !name.endsWith(QStringLiteral(".m3u8"), Qt::CaseInsensitive)) {
        return QStringLiteral("manifest.m3u8");
    }
    return name;
}

std::expected<QByteArray, QString> readBoundedLocalFile(const QString& path, qint64 maximumBytes)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(QStringLiteral("Unable to open local encrypted HLS object: %1")
                                   .arg(file.errorString()));
    }
    if (file.size() <= 0 || file.size() > maximumBytes) {
        return std::unexpected(QStringLiteral("Local encrypted HLS object is empty or exceeds its size limit"));
    }
    auto bytes = file.readAll();
    if (bytes.size() != file.size()) {
        return std::unexpected(QStringLiteral("Unable to read the complete local encrypted HLS object"));
    }
    return bytes;
}

std::expected<QUrl, QString> localResourceUrl(const QString& canonicalDirectory,
                                              const QString& relativePath)
{
    const QFileInfo resourceInfo(QDir(canonicalDirectory).filePath(relativePath));
    const auto canonicalPath = QDir::cleanPath(resourceInfo.canonicalFilePath());
    if (canonicalPath.isEmpty() || !resourceInfo.isFile() || !resourceInfo.isReadable()) {
        return std::unexpected(QStringLiteral("Local encrypted HLS resource is unavailable"));
    }
    auto root = QDir::fromNativeSeparators(QDir::cleanPath(canonicalDirectory));
    auto resource = QDir::fromNativeSeparators(canonicalPath);
    if (!root.endsWith(QLatin1Char('/'))) {
        root += QLatin1Char('/');
    }
#ifdef Q_OS_WIN
    const auto insideRoot = resource.startsWith(root, Qt::CaseInsensitive);
#else
    const auto insideRoot = resource.startsWith(root);
#endif
    if (!insideRoot) {
        return std::unexpected(QStringLiteral("Local encrypted HLS resource escapes the package directory"));
    }
    return QUrl::fromLocalFile(canonicalPath);
}
}

EncryptedHlsPlaybackProxy::EncryptedHlsPlaybackProxy(TsslStore& store, QObject* parent)
    : QObject(parent)
    , m_store(store)
{
    connect(&m_server, &QTcpServer::newConnection, this, &EncryptedHlsPlaybackProxy::handlePendingConnection);
    connect(&m_manager,
            &QNetworkAccessManager::authenticationRequired,
            this,
            [](QNetworkReply* reply, QAuthenticator* authenticator) {
                authenticator->setUser(reply->property("webdavUsername").toString());
                authenticator->setPassword(reply->property("webdavPassword").toString());
            });
    // Segment playback streams fire readyRead per chunk; coalesce the usage
    // samples instead of emitting one signal per chunk. The public signal
    // signature is preserved for existing consumers.
    connect(&m_traffic, &NetworkTrafficCoalescer::flushed,
            this, &EncryptedHlsPlaybackProxy::networkTrafficSample);
    connect(&m_rateTimer, &QTimer::timeout, this, [this] {
        const auto ms = std::max<qint64>(1, m_rateInterval.restart());
        bool changed = false;
        for (auto& session : m_sessions) {
            if (!session.received) continue;
            const auto speed = std::exchange(*session.received, 0) * 1000 / ms;
            if (std::exchange(session.bytesPerSecond, speed) != speed) changed = true;
        }
        if (changed) emit remoteSpeedChanged();
    });
}

qint64 EncryptedHlsPlaybackProxy::remoteBytesPerSecond(const QString& sessionId) const
{
    const auto session = m_sessions.constFind(sessionId);
    return session == m_sessions.cend() || !session->received ? -1 : session->bytesPerSecond;
}

void EncryptedHlsPlaybackProxy::cancelNetworkRequests()
{
    QList<QPointer<QNetworkReply>> replies;
    for (auto* reply : m_manager.findChildren<QNetworkReply*>()) replies += reply;
    for (const auto& reply : replies)
        if (reply && reply->isRunning()) reply->abort();
}

void EncryptedHlsPlaybackProxy::prepareStream(const ServerConfig& server,
                                              const QString& password,
                                              const QUrl& rootManifestUrl,
                                              std::function<void(EncryptedHlsPrepareResult)> callback)
{
    if (rootManifestUrl.path(QUrl::FullyDecoded).endsWith(QStringLiteral(".m3u8sp"), Qt::CaseInsensitive)) {
        fetchContainerMetadata(server, password, rootManifestUrl, std::nullopt,
            [this, server, password, rootManifestUrl, callback = std::move(callback)](
                std::expected<ContainerMetadata, QString> metadata) mutable {
            if (!metadata) { callback(std::unexpected(metadata.error())); return; }
            Session session {
                .containerSource = true,
                .server = server,
                .password = password,
                .remoteDirectoryUrl = remoteDirectoryFor(rootManifestUrl),
                .localManifestName = localManifestNameFor(rootManifestUrl),
                .remoteContainerUrl = rootManifestUrl,
                .remoteContainerEtag = metadata->etag,
                .containerIndex = std::move(*metadata->index),
            };
            runBackground(this, [store = m_store, manifest = std::move(metadata->manifest)]() mutable {
                return resolvePackageBytes(std::move(manifest), store);
            }, [this, session = std::move(session), callback = std::move(callback)](
                   std::expected<ResolvedPackage, QString> resolved) mutable {
                if (!resolved) { callback(std::unexpected(resolved.error())); return; }
                const auto& index = *session.containerIndex;
                if (resolved->package.version != 4 || resolved->package.containerIndexSha256 != index.sha256 ||
                    resolved->package.containerLength != index.containerLength) {
                    callback(std::unexpected(QStringLiteral("M3U8SP container metadata does not match TSSL")));
                    return;
                }
                recordSegmentOrder(session.nextSegments, resolved->package, resolved->rootManifest);
                const auto fallback = session.remoteContainerUrl.fileName();
                finishPreparingStream(std::move(*resolved), std::move(session), fallback, std::move(callback));
            });
        });
        return;
    }
    resolvePackage(server,
                   password,
                   rootManifestUrl,
                   [this, server, password, rootManifestUrl, callback = std::move(callback)](
                       std::expected<ResolvedPackage, QString> resolved) mutable {
        if (!resolved) {
            callback(std::unexpected(resolved.error()));
            return;
        }
        Session session {
            .server = server,
            .password = password,
            .remoteDirectoryUrl = remoteDirectoryFor(rootManifestUrl),
            .localManifestName = localManifestNameFor(rootManifestUrl),
        };
        finishPreparingStream(std::move(*resolved),
                              std::move(session),
                              QFileInfo(rootManifestUrl.path(QUrl::FullyDecoded)).fileName(),
                              std::move(callback));
    });
}

void EncryptedHlsPlaybackProxy::prepareLocalStream(
    const QString& rootManifestPath,
    std::function<void(EncryptedHlsPrepareResult)> callback)
{
    const QFileInfo manifestInfo(rootManifestPath);
    if (manifestInfo.fileName().endsWith(QStringLiteral(".m3u8sp"), Qt::CaseInsensitive)) {
        const auto archivePath = QDir::cleanPath(manifestInfo.canonicalFilePath());
        const auto storeDirectory = m_store.storageDirectory();
        auto* watcher = new QFutureWatcher<std::expected<ResolvedPackage, QString>>(this);
        connect(watcher, &QFutureWatcherBase::finished, watcher,
                [this, watcher, archivePath, callback = std::move(callback)]() mutable {
            auto resolved = watcher->future().takeResult(); watcher->deleteLater();
            if (!resolved) { callback(std::unexpected(resolved.error())); return; }
            Session session { .localSource = true, .containerSource = true,
                .localManifestName = QStringLiteral("index.m3u8"), .localContainerPath = archivePath,
                .containerIndex = std::move(resolved->containerIndex) };
            finishPreparingStream(std::move(*resolved), std::move(session), QFileInfo(archivePath).fileName(), std::move(callback));
        });
        watcher->setFuture(QtConcurrent::run([archivePath, storeDirectory]() -> std::expected<ResolvedPackage, QString> {
            auto index = EncryptedHlsTarContainer::readIndex(archivePath);
            if (!index) return std::unexpected(index.error());
            auto manifest = EncryptedHlsTarContainer::readEntry(archivePath, *index, index->manifestPath, maximumManifestBytes);
            if (!manifest) return std::unexpected(manifest.error());
            const TsslStore store(storeDirectory);
            auto resolved = resolvePackageBytes(std::move(*manifest), store);
            if (!resolved) return std::unexpected(resolved.error());
            if (resolved->package.version != 4 || resolved->package.containerIndexSha256 != index->sha256 ||
                resolved->package.containerLength != QFileInfo(archivePath).size()) {
                return std::unexpected(QStringLiteral("M3U8SP container metadata does not match TSSL"));
            }
            resolved->containerIndex = std::move(*index);
            return resolved;
        }));
        return;
    }
    const auto canonicalPath = QDir::cleanPath(manifestInfo.canonicalFilePath());
    if (canonicalPath.isEmpty() || !manifestInfo.isFile() || !manifestInfo.isReadable() ||
        !canonicalPath.endsWith(QStringLiteral(".m3u8s"), Qt::CaseInsensitive)) {
        callback(std::unexpected(QStringLiteral("Choose a readable local M3U8S manifest")));
        return;
    }
    const auto canonicalDirectory = QFileInfo(canonicalPath).dir().canonicalPath();
    if (canonicalDirectory.isEmpty()) {
        callback(std::unexpected(QStringLiteral("The local M3U8S package directory is unavailable")));
        return;
    }

    const auto storeDirectory = m_store.storageDirectory();
    auto* watcher = new QFutureWatcher<std::expected<ResolvedPackage, QString>>(this);
    connect(watcher,
            &QFutureWatcherBase::finished,
            watcher,
            [this, watcher, canonicalPath, canonicalDirectory, callback = std::move(callback)]() mutable {
        auto resolved = watcher->future().takeResult();
        watcher->deleteLater();
        if (!resolved) {
            callback(std::unexpected(resolved.error()));
            return;
        }
        Session session {
            .localSource = true,
            .localDirectoryPath = canonicalDirectory,
            .localManifestName = localManifestNameFor(QUrl::fromLocalFile(canonicalPath)),
        };
        finishPreparingStream(std::move(*resolved),
                              std::move(session),
                              QFileInfo(canonicalPath).fileName(),
                              std::move(callback));
    });
    watcher->setFuture(QtConcurrent::run([canonicalPath, storeDirectory]() -> std::expected<ResolvedPackage, QString> {
        auto manifest = readBoundedLocalFile(canonicalPath, maximumManifestBytes);
        if (!manifest) {
            return std::unexpected(manifest.error());
        }
        const TsslStore store(storeDirectory);
        return resolvePackageBytes(std::move(*manifest), store);
    }));
}

void EncryptedHlsPlaybackProxy::finishPreparingStream(
    ResolvedPackage resolved,
    Session session,
    QString fallbackDisplayName,
    std::function<void(EncryptedHlsPrepareResult)> callback)
{
    if (!ensureListening()) {
        callback(std::unexpected(QStringLiteral("Unable to start the local encrypted HLS proxy")));
        return;
    }
    if (resolved.package.manifestDigests.contains(session.localManifestName) ||
        resolved.package.segmentKeys.contains(session.localManifestName) ||
        resolved.package.resourceDigests.contains(session.localManifestName)) {
        callback(std::unexpected(QStringLiteral("The root manifest name conflicts with a registered package path")));
        return;
    }

    const auto displayName = resolved.sourceFileName.isEmpty()
        ? std::move(fallbackDisplayName)
        : resolved.sourceFileName;
    session.rootManifest = std::move(resolved.rootManifest);
    session.package = std::move(resolved.package);
    const auto localManifestName = session.localManifestName;
    const auto sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (session.containerSource && !session.localSource) {
        session.received = std::make_shared<qint64>(0);
        if (!m_rateTimer.isActive()) {
            m_rateInterval.start();
            m_rateTimer.start(1000);
        }
    }
    m_sessions.insert(sessionId, std::move(session));

    QUrl localUrl;
    localUrl.setScheme(QStringLiteral("http"));
    localUrl.setHost(QStringLiteral("127.0.0.1"));
    localUrl.setPort(m_server.serverPort());
    localUrl.setPath(QStringLiteral("/%1/%2").arg(sessionId, localManifestName));
    callback(EncryptedHlsPreparedStream {
        .url = localUrl,
        .sessionId = sessionId,
        .displayName = displayName,
        .sourceFileName = resolved.sourceFileName,
    });
}

void EncryptedHlsPlaybackProxy::resolveRootDigest(const ServerConfig& server,
                                                  const QString& password,
                                                  const QUrl& rootManifestUrl,
                                                  std::function<void(EncryptedHlsDigestResult)> callback)
{
    if (rootManifestUrl.path(QUrl::FullyDecoded).endsWith(QStringLiteral(".m3u8sp"), Qt::CaseInsensitive)) {
        prepareStream(server, password, rootManifestUrl,
                      [this, callback = std::move(callback)](EncryptedHlsPrepareResult prepared) mutable {
            if (!prepared) { callback(std::unexpected(prepared.error())); return; }
            const auto session = m_sessions.constFind(prepared->sessionId);
            if (session == m_sessions.cend()) { callback(std::unexpected(QStringLiteral("M3U8SP session is unavailable"))); return; }
            const auto digest = session->package.rootManifestDigest;
            revoke(prepared->sessionId);
            callback(digest);
        });
        return;
    }
    resolvePackage(server,
                   password,
                   rootManifestUrl,
                   [callback = std::move(callback)](std::expected<ResolvedPackage, QString> resolved) mutable {
        if (!resolved) {
            callback(std::unexpected(resolved.error()));
            return;
        }
        callback(resolved->package.rootManifestDigest);
    });
}

namespace {
constexpr int maximumConcurrentPreviewJobs = 4;
constexpr int previewSuccessCacheMs = 5 * 60 * 1000;
// Preview probes fire as a bounded burst against servers that throttle
// concurrency (rclone/Caddy/nginx limits, cloud-back ends returning
// sporadic 5xx/429) and against keep-alive connections the server may have
// just closed. One transient hiccup must not blank a row for the whole
// session, so failed transients are retried with a small backoff and
// failures are never cached.
constexpr int maximumPreviewRetries = 2;
constexpr int previewRetryBaseMs = 300;

// Structural/content errors are deterministic: retrying only wastes requests.
// Everything else (transport errors, HTTP status failures, malformed
// Content-Range) is treated as transient. Unknown signatures default to
// transient; a misclassified permanent error costs at most the retry budget.
bool isTransientPreviewError(const QString& error)
{
    static constexpr std::array<QStringView, 14> permanentNeedles = {
        u"exceeds the configured size limit",
        u"Invalid M3U8SP",
        u"Unsupported M3U8SP",
        u"M3U8SP manifest entry digest mismatch",
        u"M3U8SP manifest entry is missing",
        u"M3U8SP container length does not match",
        u"M3U8SP index entry is outside",
        u"Remote M3U8SP container is invalid",
        u"does not support byte ranges",
        u"M3U8S metadata",
        u"M3U8S identifier must",
        u"M3U8S source filename",
        u"HLS manifest",
        u"TSSL playlists",
    };
    return !std::ranges::any_of(permanentNeedles,
                                [&error](QStringView needle) { return error.contains(needle, Qt::CaseInsensitive); });
}
}

void EncryptedHlsPlaybackProxy::cancelPreviews()
{
    ++m_previewGeneration;
    m_pendingPreviews.clear();
    m_previewQueue.clear();
    m_activePreviewJobs = 0;
    for (auto* reply : m_manager.findChildren<QNetworkReply*>()) {
        if (reply->property("listingPreview").toBool() && reply->isRunning()) reply->abort();
    }
}

void EncryptedHlsPlaybackProxy::invalidatePreviewCache()
{
    ++m_storeGeneration;
    m_previewCache.clear();
    m_sourceFileNameIndex.reset();
    // Keep pending rows alive across an import. Old scans restart against
    // the updated store when they finish.
}

void EncryptedHlsPlaybackProxy::resolveIdentifierPreview(
    const ServerConfig& server, const QString& password, const QUrl& url,
    const QString& revision, PreviewCallback callback, qint64 listedLength)
{
    const auto key = QCryptographicHash::hash(
        server.id.toUtf8() + '\0' + server.username.toUtf8() + '\0' + url.toEncoded() + '\0' +
        QByteArray::number(listedLength) + '\0' + revision.toUtf8(), QCryptographicHash::Sha256);
    if (!revision.isEmpty()) {
        auto* cached = m_previewCache.object(key);
        if (cached && cached->expiresAt > QDateTime::currentDateTimeUtc()) {
            QTimer::singleShot(0, this, [this, generation = m_previewGeneration,
                                        callback = std::move(callback), value = cached->value] {
                if (generation == m_previewGeneration) callback(value);
            });
            return;
        }
    }
    auto& waiters = m_pendingPreviews[key];
    waiters.append(std::move(callback));
    if (waiters.size() > 1) return;
    m_previewQueue.push_back({ server, password, url, key, listedLength, m_previewGeneration, !revision.isEmpty() });
    startNextPreviewJobs();
}

void EncryptedHlsPlaybackProxy::startNextPreviewJobs()
{
    while (m_activePreviewJobs < maximumConcurrentPreviewJobs && !m_previewQueue.empty()) {
        auto job = std::move(m_previewQueue.front());
        m_previewQueue.pop_front();
        ++m_activePreviewJobs;
        runPreviewJob(std::move(job));
    }
}

void EncryptedHlsPlaybackProxy::runPreviewJob(PreviewJob job)
{
    if (job.generation != m_previewGeneration) return;
    auto finish = [this, job, storeGeneration = m_storeGeneration](EncryptedHlsIdentifierPreviewResult result) mutable {
        if (job.generation != m_previewGeneration) return;
        if (storeGeneration != m_storeGeneration) {
            runPreviewJob(std::move(job));
            return;
        }
        if (!result && job.attempt < maximumPreviewRetries && isTransientPreviewError(result.error())) {
            const int delayMs = previewRetryBaseMs << job.attempt++;
            QTimer::singleShot(delayMs, this, [this, job] { runPreviewJob(job); });
            return;
        }
        if (result && job.cacheable) {
            m_previewCache.insert(job.key, new PreviewCacheEntry {
                QDateTime::currentDateTimeUtc().addMSecs(previewSuccessCacheMs), *result });
        }
        --m_activePreviewJobs;
        const auto callbacks = m_pendingPreviews.take(job.key);
        for (const auto& callback : callbacks) {
            if (callback) callback(result);
        }
        startNextPreviewJobs();
    };
    if (!job.url.fileName().endsWith(QStringLiteral(".m3u8sp"), Qt::CaseInsensitive)) {
        resolvePreviewFromFullManifest(job, std::move(finish));
        return;
    }
    static const QRegularExpression standardName(
        QStringLiteral(R"(\Am3u8s_([0-9a-f]{64})(?:_[1-9][0-9]*)?\.m3u8sp\z)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = standardName.match(job.url.fileName());
    if (job.listedLength > 0 && match.hasMatch() && job.attempt == 0) {
        runBackground(this, [store = m_store, digest = QByteArray::fromHex(match.captured(1).toLatin1()),
                             length = job.listedLength] {
            return localContainerPreview(store, digest, length);
        }, [this, job, finish](auto local) mutable {
            if (job.generation != m_previewGeneration) return;
            if (local) finish(std::move(*local));
            else resolvePreviewFromContainerHead(job, std::move(finish));
        });
        return;
    }
    resolvePreviewFromContainerHead(job, std::move(finish));
}

void EncryptedHlsPlaybackProxy::lookupLegacyName(QByteArray identifier, PreviewCallback done)
{
    if (m_sourceFileNameIndex) {
        done(EncryptedHlsIdentifierPreview { shortIdentifier(identifier), m_sourceFileNameIndex->value(identifier) });
        return;
    }
    m_indexWaiters.append([this, identifier, done = std::move(done)] {
        lookupLegacyName(identifier, done);
    });
    if (m_indexWaiters.size() != 1) return;
    runBackground(this, [store = m_store] { return store.sourceFileNameByIdentifier(); },
                  [this, generation = m_storeGeneration](auto index) {
        if (generation == m_storeGeneration)
            m_sourceFileNameIndex = index ? std::move(*index) : QHash<QByteArray, QString> {};
        const auto waiters = std::exchange(m_indexWaiters, {});
        for (const auto& waiter : waiters) waiter();
    });
}

void EncryptedHlsPlaybackProxy::resolvePreviewFromFullManifest(const PreviewJob& job, PreviewCallback done)
{
    auto* probe = fetchRemoteRange(job.server, job.password, job.url, 0, m3u8sMetadataProbeBytes - 1,
                     m3u8sMetadataProbeBytes, {},
                     [this, job, done](std::expected<RemoteRangeResult, QString> head) {
        if (job.generation != m_previewGeneration) return;
        if (head) {
            if (auto metadata = parseManifestMetadataHead(head->bytes)) {
                if (metadata->encryptedSourceFileName.isEmpty())
                    done(EncryptedHlsIdentifierPreview { shortIdentifier(metadata->identifier), {} });
                else
                    lookupLegacyName(metadata->identifier, done);
                return;
            }
        }
        auto* full = fetchRemoteBytes(job.server, job.password, job.url, maximumManifestBytes, {},
                         [this, job, done](std::expected<QByteArray, QString> manifest) {
            if (job.generation != m_previewGeneration) return;
            if (!manifest) { done(std::unexpected(manifest.error())); return; }
            runBackground(this, [store = m_store, bytes = std::move(*manifest)]() mutable -> EncryptedHlsIdentifierPreviewResult {
                auto identifier = HlsManifestValidator::extractM3u8sIdentifier(bytes);
                if (!identifier) return std::unexpected(identifier.error());
                EncryptedHlsIdentifierPreview result { shortIdentifier(*identifier), {} };
                if (auto resolved = resolvePackageBytes(std::move(bytes), store))
                    result.sourceFileName = std::move(resolved->sourceFileName);
                return result;
            }, done);
        });
        if (full) full->setProperty("listingPreview", true);
    });
    if (probe) probe->setProperty("listingPreview", true);
}

void EncryptedHlsPlaybackProxy::resolvePreviewFromContainerHead(const PreviewJob& job, PreviewCallback done)
{
    fetchContainerMetadata(job.server, job.password, job.url, job.generation,
        [this, done](std::expected<ContainerMetadata, QString> data) {
        if (!data) { done(std::unexpected(data.error())); return; }
        const auto& index = *data->index;
        const auto digest = index.entry(index.manifestPath)->sha256;
        runBackground(this, [store = m_store, head = std::move(data->manifest), digest,
                             length = index.containerLength, hash = index.sha256]() -> EncryptedHlsIdentifierPreviewResult {
            const auto metadata = parseManifestMetadataHead(head);
            if (!metadata) return std::unexpected(metadata.error());
            if (auto local = localContainerPreview(store, digest, length, hash, &*metadata)) return *local;
            return EncryptedHlsIdentifierPreview { shortIdentifier(metadata->identifier), {} };
        }, done);
    });
}

void EncryptedHlsPlaybackProxy::fetchContainerMetadata(
    const ServerConfig& server, const QString& password, const QUrl& url,
    std::optional<quint64> previewGeneration,
    std::function<void(std::expected<ContainerMetadata, QString>)> done)
{
    constexpr qint64 probeSize = 64 * 1024;
    const auto stale = [this, previewGeneration] {
        return previewGeneration && *previewGeneration != m_previewGeneration;
    };
    const auto read = [this, server, password, url, previewGeneration](
                          qint64 start, qint64 length, const QByteArray& etag,
                          std::function<void(std::expected<RemoteRangeResult, QString>)> callback) {
        auto* reply = fetchRemoteRange(server, password, url, start, start + length - 1,
                                       length, etag, std::move(callback));
        if (reply && previewGeneration) reply->setProperty("listingPreview", true);
    };
    const auto readManifest = [read, stale, done, previewGeneration](
                                  RemoteRangeResult prefix,
                                  std::expected<EncryptedHlsTarIndex, QString> parsed) {
        if (stale()) return;
        if (!parsed) { done(std::unexpected(parsed.error())); return; }
        auto index = std::make_shared<EncryptedHlsTarIndex>(std::move(*parsed));
        auto* entry = index->entry(index->manifestPath);
        if (!entry || entry->size <= 0) {
            done(std::unexpected(QStringLiteral("M3U8SP manifest entry is missing or empty")));
            return;
        }
        const auto wanted = previewGeneration ? std::min(entry->size, m3u8sMetadataProbeBytes) : entry->size;
        if (wanted > maximumManifestBytes) {
            done(std::unexpected(QStringLiteral("M3U8SP manifest exceeds the configured size limit")));
            return;
        }
        const auto available = std::clamp<qint64>(prefix.bytes.size() - entry->dataOffset, 0, wanted);
        QByteArray bytes;
        if (available) bytes = prefix.bytes.mid(entry->dataOffset, available);
        auto complete = [done, stale, index, entry, wanted, bytes = std::move(bytes), etag = prefix.etag](
                            std::expected<RemoteRangeResult, QString> tail) mutable {
            if (stale()) return;
            if (!tail) { done(std::unexpected(tail.error())); return; }
            if (tail->totalLength != index->containerLength || bytes.size() + tail->bytes.size() != wanted) {
                done(std::unexpected(QStringLiteral("Remote M3U8SP object changed or is incomplete")));
                return;
            }
            bytes.append(tail->bytes);
            if (wanted == entry->size) {
                if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256) != entry->sha256) {
                    done(std::unexpected(QStringLiteral("M3U8SP manifest entry digest mismatch")));
                    return;
                }
            } else {
                // Drop any split UTF-8 sequence at the preview boundary.
                const auto newline = bytes.lastIndexOf('\n');
                if (newline <= 0) {
                    done(std::unexpected(QStringLiteral("M3U8SP manifest head window is not line aligned")));
                    return;
                }
                bytes.truncate(newline);
            }
            done(ContainerMetadata { index, std::move(bytes), etag });
        };
        if (available == wanted) {
            complete(RemoteRangeResult { {}, prefix.etag, prefix.totalLength });
        } else {
            read(entry->dataOffset + available, wanted - available, prefix.etag, std::move(complete));
        }
    };
    const auto parse = [this, readManifest](RemoteRangeResult prefix) {
        runBackground(this, [bytes = prefix.bytes, length = prefix.totalLength] {
            return EncryptedHlsTarContainer::readIndexPrefix(bytes, length);
        }, [readManifest, prefix](auto result) mutable {
            readManifest(std::move(prefix), std::move(result));
        });
    };
    read(0, probeSize, {}, [read, parse, stale, done, previewGeneration](
                              std::expected<RemoteRangeResult, QString> probe) {
        if (stale()) return;
        if (!probe) { done(std::unexpected(probe.error())); return; }
        if (!previewGeneration && (probe->etag.isEmpty() || probe->etag.startsWith("W/"))) {
            done(std::unexpected(QStringLiteral("Remote M3U8SP object has no stable ETag")));
            return;
        }
        const auto size = EncryptedHlsTarContainer::indexSizeFromPrefix(probe->bytes);
        if (!size) { done(std::unexpected(size.error())); return; }
        const qint64 wanted = 512 + *size;
        if (wanted > probe->totalLength) {
            done(std::unexpected(QStringLiteral("Remote M3U8SP container is invalid")));
            return;
        }
        const auto available = probe->bytes.size();
        if (available >= wanted) { parse(std::move(*probe)); return; }
        const auto etag = probe->etag;
        read(available, wanted - available, etag,
             [stale, parse, done, prefix = std::move(*probe)](
                 std::expected<RemoteRangeResult, QString> tail) mutable {
            if (stale()) return;
            if (!tail) { done(std::unexpected(tail.error())); return; }
            if (tail->totalLength != prefix.totalLength) {
                done(std::unexpected(QStringLiteral("Remote M3U8SP object changed")));
                return;
            }
            prefix.bytes.append(tail->bytes);
            parse(std::move(prefix));
        });
    });
}

void EncryptedHlsPlaybackProxy::revoke(const QString& sessionId)
{
    auto session = m_sessions.find(sessionId);
    if (session == m_sessions.end()) {
        return;
    }
    session->package.sourceFileNameKey.fill('\0');
    for (auto key = session->package.segmentKeys.begin(); key != session->package.segmentKeys.end(); ++key) {
        key.value().fill('\0');
    }
    m_sessions.erase(session);
    if (std::ranges::none_of(m_sessions, [](const Session& value) { return bool(value.received); }))
        m_rateTimer.stop();
    if (m_prefetch && m_prefetch->sessionId == sessionId) discardPrefetch();
    for (auto* socket : m_server.findChildren<QTcpSocket*>()) {
        if (socket->property("encryptedHlsSessionId").toString() == sessionId) socket->abort();
    }
}

void EncryptedHlsPlaybackProxy::resolvePackage(
    const ServerConfig& server,
    const QString& password,
    const QUrl& rootManifestUrl,
    std::function<void(std::expected<ResolvedPackage, QString>)> callback)
{
    fetchRemoteBytes(server,
                     password,
                     rootManifestUrl,
                     maximumManifestBytes,
                     {},
                     [this, callback = std::move(callback)](std::expected<QByteArray, QString> manifest) mutable {
        if (!manifest) {
            callback(std::unexpected(manifest.error()));
            return;
        }
        auto resolved = resolvePackageBytes(std::move(*manifest), m_store);
        callback(std::move(resolved));
    });
}

std::expected<EncryptedHlsPlaybackProxy::ResolvedPackage, QString>
EncryptedHlsPlaybackProxy::resolvePackageBytes(QByteArray manifest, const TsslStore& store)
{
    if (auto validated = HlsManifestValidator::validate(manifest); !validated) {
        return std::unexpected(validated.error());
    }

    const auto digest = QCryptographicHash::hash(manifest, QCryptographicHash::Sha256);
    auto package = store.packageForRootDigest(digest);
    if (!package) {
        return std::unexpected(package.error());
    }
    if (!*package) {
        return std::unexpected(QStringLiteral("No matching local TSSL package was found. Restore it and try again."));
    }
    auto manifestIdentifier = HlsManifestValidator::extractM3u8sIdentifier(manifest);
    if (!manifestIdentifier) {
        return std::unexpected(manifestIdentifier.error());
    }
    if ((**package).identifier != *manifestIdentifier) {
        return std::unexpected(QStringLiteral("The M3U8S manifest and local TSSL identifier do not match"));
    }

    QString sourceFileName;
    if ((**package).version == 3 || (**package).version == 4) {
        auto encryptedSourceFileName = HlsManifestValidator::extractEncryptedSourceFileName(manifest);
        if (!encryptedSourceFileName) {
            return std::unexpected(encryptedSourceFileName.error());
        }
        if (*encryptedSourceFileName != (**package).encryptedSourceFileName) {
            return std::unexpected(QStringLiteral("The M3U8S manifest and local TSSL source filename do not match"));
        }
        auto decryptedSourceFileName = (**package).decryptedSourceFileName();
        if (!decryptedSourceFileName) {
            return std::unexpected(decryptedSourceFileName.error());
        }
        if (!*decryptedSourceFileName) {
            return std::unexpected(QStringLiteral("TSSL v3 does not contain a recoverable source filename"));
        }
        sourceFileName = **decryptedSourceFileName;
    } else if (manifest.contains(QByteArrayLiteral("#M3U8S-SOURCE-NAME:"))) {
        return std::unexpected(QStringLiteral("TSSL v2 cannot authenticate M3U8S source filename metadata"));
    }
    return ResolvedPackage {
        .rootManifest = std::move(manifest),
        .package = std::move(**package),
        .sourceFileName = std::move(sourceFileName),
        .containerIndex = std::nullopt,
    };
}

QNetworkReply* EncryptedHlsPlaybackProxy::fetchRemoteBytes(
    const ServerConfig& server,
    const QString& password,
    const QUrl& url,
    qint64 maximumBytes,
    const QByteArray& range,
    std::function<void(std::expected<QByteArray, QString>)> callback)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("vibePlayerQT/0.1"));
    request.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("*/*"));
    request.setRawHeader(QByteArrayLiteral("Accept-Encoding"), QByteArrayLiteral("identity"));
    if (!range.isEmpty()) request.setRawHeader(QByteArrayLiteral("Range"), range);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);

    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    auto* reply = m_manager.get(request);
    reply->setReadBufferSize(256 * 1024);
    reply->setProperty("encryptedHlsRange", range);
    reply->setProperty("webdavUsername", server.username);
    reply->setProperty("webdavPassword", password);
    wireReply(reply, server);

    auto buffer = std::make_shared<QByteArray>();
    buffer->reserve(static_cast<qsizetype>(std::min<qint64>(maximumBytes, 1024 * 1024)));
    auto readAvailable = [this, reply, buffer, maximumBytes, server]() {
        if (!reply->isOpen()) return; // Aborting a revoked response closes its device.
        const auto chunk = reply->readAll();
        if (!chunk.isEmpty()) {
            m_traffic.record(server.id,
                             server.name,
                             serviceTypeToString(server.serviceType),
                             chunk.size(),
                             0);
            buffer->append(chunk);
        }
        if (buffer->size() > maximumBytes && reply->isRunning()) {
            reply->setProperty("encryptedHlsTooLarge", true);
            reply->abort();
        }
    };
    connect(reply, &QNetworkReply::readyRead, reply, readAvailable);
    connect(reply,
            &QNetworkReply::finished,
            reply,
            [reply, buffer, readAvailable, callback = std::move(callback)]() mutable {
        readAvailable();
        if (reply->property("encryptedHlsTooLarge").toBool()) {
            callback(std::unexpected(QStringLiteral("Remote encrypted HLS object exceeds the configured size limit")));
        } else if (reply->error() != QNetworkReply::NoError) {
            const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            callback(std::unexpected(status >= 400
                                         ? QStringLiteral("WebDAV returned HTTP %1").arg(status)
                                         : reply->errorString()));
        } else if (!reply->property("encryptedHlsRange").toByteArray().isEmpty() &&
                   reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 206) {
            callback(std::unexpected(QStringLiteral("Remote M3U8SP server does not support byte ranges")));
        } else {
            callback(std::move(*buffer));
        }
        reply->deleteLater();
    });
    return reply;
}

QNetworkReply* EncryptedHlsPlaybackProxy::fetchRemoteRange(
    const ServerConfig& server,
    const QString& password,
    const QUrl& url,
    qint64 start,
    qint64 end,
    qint64 maximumBytes,
    const QByteArray& expectedEtag,
    std::function<void(std::expected<RemoteRangeResult, QString>)> callback,
    std::shared_ptr<qint64> received)
{
    if (start < 0 || end < start || maximumBytes < end - start + 1) {
        callback(std::unexpected(QStringLiteral("Invalid M3U8SP byte range")));
        return nullptr;
    }
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("vibePlayerQT/0.1"));
    request.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("*/*"));
    request.setRawHeader(QByteArrayLiteral("Accept-Encoding"), QByteArrayLiteral("identity"));
    request.setRawHeader(QByteArrayLiteral("Range"), QByteArrayLiteral("bytes=") + QByteArray::number(start) + '-' + QByteArray::number(end));
    if (!expectedEtag.isEmpty() && !expectedEtag.startsWith("W/"))
        request.setRawHeader(QByteArrayLiteral("If-Match"), expectedEtag);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    auto* reply = m_manager.get(request);
    reply->setReadBufferSize(256 * 1024);
    reply->setProperty("webdavUsername", server.username);
    reply->setProperty("webdavPassword", password);
    wireReply(reply, server);
    auto buffer = std::make_shared<QByteArray>();
    // Cap capacity growth for speculative reads. Only session traffic contributes
    // to the speed display, independently of the service-wide usage counter.
    if (received && maximumBytes <= prefetchBudgetBytes) buffer->reserve(maximumBytes);
    auto drain = [this, reply, buffer, maximumBytes, server, received]() {
        if (!reply->isOpen()) return;
        const auto chunk = reply->readAll();
        if (!chunk.isEmpty()) {
            m_traffic.record(server.id, server.name, serviceTypeToString(server.serviceType), chunk.size(), 0);
            if (received) *received += chunk.size();
            if (chunk.size() > maximumBytes - buffer->size()) {
                reply->setProperty("encryptedHlsTooLarge", true);
                if (reply->isRunning()) reply->abort();
                return;
            }
            buffer->append(chunk);
        }
    };
    connect(reply, &QNetworkReply::readyRead, reply, drain);
    connect(reply, &QNetworkReply::finished, reply,
            [reply, buffer, drain, start, end, maximumBytes, expectedEtag, callback = std::move(callback)]() mutable {
        drain();
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->property("encryptedHlsTooLarge").toBool() || buffer->size() > maximumBytes) {
            callback(std::unexpected(QStringLiteral("Remote encrypted HLS object exceeds the configured size limit")));
        } else if (reply->error() != QNetworkReply::NoError) {
            callback(std::unexpected(status == 412 ? QStringLiteral("Remote M3U8SP object changed") : reply->errorString()));
        } else if (status != 206) {
            callback(std::unexpected(QStringLiteral("Remote M3U8SP server does not support byte ranges")));
        } else {
            const auto contentRange = reply->rawHeader(QByteArrayLiteral("Content-Range"));
            static const QRegularExpression pattern(QStringLiteral("^bytes (\\d+)-(\\d+)/(\\d+)$"));
            const auto match = pattern.match(QString::fromLatin1(contentRange));
            bool startOk = false, endOk = false, totalOk = false;
            const auto responseStart = match.captured(1).toLongLong(&startOk);
            const auto responseEnd = match.captured(2).toLongLong(&endOk);
            const auto total = match.captured(3).toLongLong(&totalOk);
            const auto etag = reply->rawHeader(QByteArrayLiteral("ETag"));
            if (!match.hasMatch() || !startOk || !endOk || !totalOk || responseStart != start || responseEnd < start || responseEnd > end || total <= responseEnd ||
                buffer->size() != responseEnd - start + 1 || (!expectedEtag.isEmpty() && etag != expectedEtag)) {
                callback(std::unexpected(QStringLiteral("Remote M3U8SP Content-Range or ETag is invalid")));
            } else {
                callback(RemoteRangeResult { std::move(*buffer), etag, total });
            }
        }
        reply->deleteLater();
    });
    return reply;
}

void EncryptedHlsPlaybackProxy::fetchLocalBytes(
    const QString& path,
    qint64 maximumBytes,
    std::function<void(std::expected<QByteArray, QString>)> callback)
{
    auto* watcher = new QFutureWatcher<std::expected<QByteArray, QString>>(this);
    connect(watcher,
            &QFutureWatcherBase::finished,
            watcher,
            [watcher, callback = std::move(callback)]() mutable {
        auto result = watcher->future().takeResult();
        watcher->deleteLater();
        callback(std::move(result));
    });
    watcher->setFuture(QtConcurrent::run([path, maximumBytes]() {
        return readBoundedLocalFile(path, maximumBytes);
    }));
}

QNetworkReply* EncryptedHlsPlaybackProxy::fetchSessionBytes(
    const Session& session,
    const QUrl& sourceUrl,
    const QString& relativePath,
    qint64 maximumBytes,
    std::function<void(std::expected<QByteArray, QString>)> callback)
{
    if (session.containerSource) {
        const auto* entry = session.containerIndex ? session.containerIndex->entry(relativePath) : nullptr;
        if (!entry || entry->size > maximumBytes) {
            callback(std::unexpected(QStringLiteral("M3U8SP entry is unavailable or too large")));
            return nullptr;
        }
        if (session.localSource) {
            auto* watcher = new QFutureWatcher<std::expected<QByteArray, QString>>(this);
            connect(watcher, &QFutureWatcherBase::finished, watcher,
                    [watcher, callback = std::move(callback)]() mutable {
                auto result = watcher->future().takeResult();
                watcher->deleteLater();
                callback(std::move(result));
            });
            watcher->setFuture(QtConcurrent::run(
                [path = session.localContainerPath, entry = *entry, maximumBytes]() {
                    return EncryptedHlsTarContainer::readEntry(path, entry, maximumBytes);
                }));
            return nullptr;
        }
        return fetchRemoteRange(session.server, session.password, session.remoteContainerUrl,
                                entry->dataOffset, entry->dataOffset + entry->size - 1,
                                entry->size, session.remoteContainerEtag,
                                [callback = std::move(callback), size = entry->size,
                                 length = session.containerIndex->containerLength](
                                     std::expected<RemoteRangeResult, QString> result) mutable {
            if (!result) callback(std::unexpected(result.error()));
            else if (result->bytes.size() != size || result->totalLength != length)
                callback(std::unexpected(QStringLiteral("Remote M3U8SP object changed or is incomplete")));
            else callback(std::move(result->bytes));
        }, session.received);
    }
    if (session.localSource) {
        fetchLocalBytes(sourceUrl.toLocalFile(), maximumBytes, std::move(callback));
        return nullptr;
    }
    return fetchRemoteBytes(session.server,
                            session.password,
                            sourceUrl,
                            maximumBytes,
                            {},
                            std::move(callback));
}

bool EncryptedHlsPlaybackProxy::ensureListening()
{
    if (m_server.isListening()) {
        return true;
    }
    if (!m_server.listen(QHostAddress::LocalHost, 0)) {
        AppLogger::warning(QStringLiteral("encrypted-hls"),
                           QStringLiteral("Unable to start encrypted HLS loopback proxy"));
        return false;
    }
    AppLogger::info(QStringLiteral("encrypted-hls"),
                    QStringLiteral("Encrypted HLS proxy listening on localhost"));
    return true;
}

void EncryptedHlsPlaybackProxy::handlePendingConnection()
{
    while (auto* socket = m_server.nextPendingConnection()) {
        auto buffer = std::make_shared<QByteArray>();
        auto* deadline = new QTimer(socket);
        deadline->setSingleShot(true);
        connect(deadline, &QTimer::timeout, socket, [socket] {
            socket->setProperty("encryptedHlsRequestStarted", true);
            writeError(socket, 408);
        });
        deadline->start(15'000);
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer, deadline]() {
            if (socket->property("encryptedHlsRequestStarted").toBool()) {
                while (socket->bytesAvailable() > 0) socket->read(8192);
                return;
            }
            buffer->append(socket->read(maximumRequestHeaderBytes + 1 - buffer->size()));
            const auto headerEnd = buffer->indexOf("\r\n\r\n");
            if ((headerEnd < 0 && buffer->size() >= maximumRequestHeaderBytes) ||
                headerEnd + 4 > maximumRequestHeaderBytes) {
                deadline->stop();
                socket->setProperty("encryptedHlsRequestStarted", true);
                while (socket->bytesAvailable() > 0) socket->read(8192);
                writeError(socket, 431);
                return;
            }
            if (headerEnd < 0) {
                return;
            }
            const auto request = buffer->left(headerEnd + 4);
            buffer->clear();
            deadline->stop();
            // One response per connection; never start multiple full-segment
            // allocations for pipelined/repeated request headers.
            if (socket->property("encryptedHlsRequestStarted").toBool()) return;
            socket->setProperty("encryptedHlsRequestStarted", true);
            handleRequest(socket, request);
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
    }
}

void EncryptedHlsPlaybackProxy::handleRequest(QTcpSocket* socket, const QByteArray& requestBytes)
{
    const auto lines = requestBytes.split('\n');
    if (lines.isEmpty()) {
        writeError(socket, 400);
        return;
    }
    const auto requestLine = lines.front().trimmed().split(' ');
    if (requestLine.size() < 2) {
        writeError(socket, 400);
        return;
    }
    const auto method = requestLine.at(0).toUpper();
    if (method != QByteArrayLiteral("GET") && method != QByteArrayLiteral("HEAD")) {
        writeError(socket, 405);
        return;
    }

    const auto requestUrl = QUrl::fromEncoded(requestLine.at(1), QUrl::StrictMode);
    const auto path = requestUrl.path(QUrl::FullyDecoded);
    const auto sessionId = path.section(QLatin1Char('/'), 1, 1);
    const auto rawRelativePath = path.section(QLatin1Char('/'), 2);
    const auto session = m_sessions.constFind(sessionId);
    if (!requestUrl.isValid() || sessionId.isEmpty() || session == m_sessions.cend()) {
        writeError(socket, 404);
        return;
    }
    const auto headers = parseHeaders(lines);
    socket->setProperty("encryptedHlsSessionId", sessionId);

    if (rawRelativePath == session->localManifestName) {
        writeVerifiedBytes(socket,
                           session->rootManifest,
                           method,
                           QByteArrayLiteral("application/vnd.apple.mpegurl; charset=utf-8"),
                           headers);
        return;
    }
    auto relativePath = normalizedRequestPath(rawRelativePath);
    if (!relativePath) {
        emit streamFailed(sessionId, QStringLiteral("Rejected an unsafe HLS resource path"));
        writeError(socket, 403);
        return;
    }

    QUrl relativeUrl;
    relativeUrl.setPath(*relativePath);
    relativeUrl.setQuery(requestUrl.query(QUrl::FullyDecoded));
    QUrl sourceUrl;
    if (session->containerSource) {
        sourceUrl = session->remoteContainerUrl;
    } else if (session->localSource) {
        auto localUrl = localResourceUrl(session->localDirectoryPath, *relativePath);
        if (!localUrl) {
            emit streamFailed(sessionId, QStringLiteral("An HLS resource is missing or outside the package directory"));
            writeError(socket, 403);
            return;
        }
        sourceUrl = std::move(*localUrl);
    } else {
        sourceUrl = session->remoteDirectoryUrl.resolved(relativeUrl);
        if (sourceUrl.scheme() != session->remoteDirectoryUrl.scheme() ||
            sourceUrl.host() != session->remoteDirectoryUrl.host() ||
            sourceUrl.port() != session->remoteDirectoryUrl.port() ||
            !sourceUrl.path(QUrl::FullyDecoded).startsWith(
                session->remoteDirectoryUrl.path(QUrl::FullyDecoded))) {
            writeError(socket, 403);
            return;
        }
    }

    if (session->package.segmentKeys.contains(*relativePath)) {
        serveSegment(socket,
                     sessionId,
                     *relativePath,
                     sourceUrl,
                     method,
                     headers,
                     session->package.segmentKeys.value(*relativePath));
        return;
    }
    if (session->package.manifestDigests.contains(*relativePath)) {
        serveManifest(socket,
                      sessionId,
                      *session,
                      *relativePath,
                      sourceUrl,
                      method,
                      session->package.manifestDigests.value(*relativePath));
        return;
    }
    if (session->package.resourceDigests.contains(*relativePath)) {
        serveResource(socket,
                      sessionId,
                      *session,
                      *relativePath,
                      sourceUrl,
                      method,
                      headers,
                      session->package.resourceDigests.value(*relativePath));
        return;
    }
    emit streamFailed(sessionId, QStringLiteral("The HLS manifest references a resource absent from TSSL"));
    writeError(socket, 404);
}

void EncryptedHlsPlaybackProxy::serveManifest(QTcpSocket* socket,
                                              const QString& sessionId,
                                              const Session& session,
                                              const QString& relativePath,
                                              const QUrl& remoteUrl,
                                              const QByteArray& method,
                                              const QByteArray& expectedDigest)
{
    const QPointer<QTcpSocket> guardedSocket(socket);
    auto* reply = fetchSessionBytes(session,
                                   remoteUrl,
                                   relativePath, maximumManifestBytes,
                                   [this, guardedSocket, sessionId, relativePath, method, expectedDigest](
                                       std::expected<QByteArray, QString> manifest) {
        if (!guardedSocket || !m_sessions.contains(sessionId)) {
            return;
        }
        if (!manifest || QCryptographicHash::hash(*manifest, QCryptographicHash::Sha256) != expectedDigest ||
            !HlsManifestValidator::validate(*manifest, relativePath)) {
            AppLogger::warning(QStringLiteral("encrypted-hls"),
                               QStringLiteral("Rejected an invalid or untrusted child manifest"));
            emit streamFailed(sessionId, QStringLiteral("A child manifest is missing or failed integrity validation"));
            writeError(guardedSocket, 502);
            return;
        }
        auto& current = m_sessions[sessionId];
        if (current.containerSource && !current.localSource)
            recordSegmentOrder(current.nextSegments, current.package, *manifest, relativePath);
        writeVerifiedBytes(guardedSocket,
                           std::move(*manifest),
                           method,
                           QByteArrayLiteral("application/vnd.apple.mpegurl; charset=utf-8"),
                           {});
    });
    if (reply) {
        connect(socket, &QTcpSocket::disconnected, reply, [reply]() {
            if (reply->isRunning()) {
                reply->abort();
            }
        });
    }
}

void EncryptedHlsPlaybackProxy::discardPrefetch()
{
    auto pending = std::exchange(m_prefetch, {});
    if (pending && pending->reply && pending->reply->isRunning()) pending->reply->abort();
}

void EncryptedHlsPlaybackProxy::prefetchNext(const QString& sessionId, const QString& path)
{
    const auto session = m_sessions.constFind(sessionId);
    if (session == m_sessions.cend() || !session->containerIndex || session->localSource) return;
    const auto next = session->nextSegments.value(path);
    if (next.isEmpty()) return;
    const auto* entry = session->containerIndex->entry(next);
    if (!entry || entry->size <= 0 || entry->size > prefetchBudgetBytes || m_prefetch) return;

    auto pending = std::make_shared<Prefetch>();
    pending->sessionId = sessionId;
    pending->path = next;
    m_prefetch = pending;
    pending->reply = fetchSessionBytes(*session, session->remoteContainerUrl, next, prefetchBudgetBytes,
        [this, pending](std::expected<QByteArray, QString> bytes) {
            if (pending->consumer) {
                auto consume = std::move(pending->consumer);
                consume(std::move(bytes));
            } else if (m_prefetch == pending) {
                if (bytes) pending->bytes = std::move(*bytes);
                else m_prefetch.reset();
            }
        });
}

void EncryptedHlsPlaybackProxy::requestSegment(QTcpSocket* socket, const QString& sessionId,
                                               const QString& path, const QUrl& url,
                                               bool allowPrefetch, SegmentCallback callback)
{
    const auto session = m_sessions.constFind(sessionId);
    if (session == m_sessions.cend()) return;
    const auto bindSocket = [socket](QNetworkReply* reply) {
        if (reply) {
            connect(socket, &QTcpSocket::disconnected, reply, [reply] {
                if (reply->isRunning()) reply->abort();
            });
        }
    };
    if (allowPrefetch && session->containerSource && !session->localSource) {
        if (m_prefetch && m_prefetch->sessionId == sessionId && m_prefetch->path == path) {
            // Promote the existing transfer to a demand read. Only the
            // speculative slot counts against the extra ciphertext budget.
            auto hit = std::exchange(m_prefetch, {});
            if (!hit->bytes.isEmpty()) {
                callback(std::move(hit->bytes));
            } else {
                bindSocket(hit->reply);
                hit->consumer = [this, socket = QPointer<QTcpSocket>(socket), sessionId, path, url,
                                 callback = std::move(callback)](auto bytes) mutable {
                    if (!socket || socket->state() != QAbstractSocket::ConnectedState ||
                        !m_sessions.contains(sessionId)) return;
                    if (bytes) callback(std::move(bytes));
                    else requestSegment(socket, sessionId, path, url, false, std::move(callback));
                };
            }
            prefetchNext(sessionId, path);
            return;
        }
        if (m_prefetch && m_prefetch->sessionId == sessionId) discardPrefetch();
        bindSocket(fetchSessionBytes(*session, url, path, maximumEncryptedSegmentBytes, std::move(callback)));
        prefetchNext(sessionId, path);
        return;
    }
    bindSocket(fetchSessionBytes(*session, url, path, maximumEncryptedSegmentBytes, std::move(callback)));
}

void EncryptedHlsPlaybackProxy::serveSegment(QTcpSocket* socket,
                                             const QString& sessionId,
                                             const QString& relativePath,
                                             const QUrl& remoteUrl,
                                             const QByteArray& method,
                                             const QHash<QByteArray, QByteArray>& requestHeaders,
                                             const QByteArray& key)
{
    const QPointer<QTcpSocket> guardedSocket(socket);
    requestSegment(socket, sessionId, relativePath, remoteUrl, method == QByteArrayLiteral("GET"),
                   [this, guardedSocket, sessionId, relativePath, method, requestHeaders, key](
                                       std::expected<QByteArray, QString> encrypted) {
        if (!guardedSocket || guardedSocket->state() != QAbstractSocket::ConnectedState || !m_sessions.contains(sessionId)) {
            return;
        }
        if (!encrypted) {
            AppLogger::warning(QStringLiteral("encrypted-hls"),
                               QStringLiteral("Unable to download encrypted TS segment"));
            emit streamFailed(sessionId, QStringLiteral("An encrypted video segment could not be read"));
            writeError(guardedSocket, 502);
            return;
        }

        auto* watcher = new QFutureWatcher<std::expected<QByteArray, QString>>(this);
        connect(watcher,
                &QFutureWatcherBase::finished,
                watcher,
                [this, watcher, guardedSocket, sessionId, relativePath, method, requestHeaders]() {
            auto plaintext = watcher->future().takeResult();
            watcher->deleteLater();
            if (!guardedSocket || guardedSocket->state() != QAbstractSocket::ConnectedState || !m_sessions.contains(sessionId)) {
                if (plaintext) plaintext->fill('\0');
                return;
            }
            if (!plaintext) {
                AppLogger::warning(QStringLiteral("encrypted-hls"),
                                   QStringLiteral("Rejected TS segment because GCM authentication failed: %1")
                                       .arg(relativePath));
                emit streamFailed(sessionId, QStringLiteral("A video segment failed AES-GCM authentication"));
                writeError(guardedSocket, 502);
                return;
            }
            writeVerifiedBytes(guardedSocket,
                               std::move(*plaintext),
                               method,
                               QByteArrayLiteral("video/mp2t"),
                               requestHeaders,
                               true);
        });
        watcher->setFuture(QtConcurrent::run(
            [encrypted = std::move(*encrypted), segmentKey = QByteArray(key)]() mutable {
            auto plaintext = AesGcmDecryptor::decryptTsSegmentInPlace(std::move(encrypted), segmentKey);
            segmentKey.fill('\0');
            return plaintext;
        }));
    });
}

void EncryptedHlsPlaybackProxy::serveResource(QTcpSocket* socket,
                                              const QString& sessionId,
                                              const Session& session,
                                              const QString& relativePath,
                                              const QUrl& remoteUrl,
                                              const QByteArray& method,
                                              const QHash<QByteArray, QByteArray>& requestHeaders,
                                              const QByteArray& expectedDigest)
{
    const QPointer<QTcpSocket> guardedSocket(socket);
    auto* reply = fetchSessionBytes(session,
                                   remoteUrl,
                                   relativePath, maximumResourceBytes,
                                   [this, guardedSocket, sessionId, relativePath, method, requestHeaders, expectedDigest](
                                       std::expected<QByteArray, QString> resource) {
        if (!guardedSocket || !m_sessions.contains(sessionId)) {
            return;
        }
        if (!resource || QCryptographicHash::hash(*resource, QCryptographicHash::Sha256) != expectedDigest) {
            AppLogger::warning(QStringLiteral("encrypted-hls"),
                               QStringLiteral("Rejected an auxiliary HLS resource with a digest mismatch"));
            emit streamFailed(sessionId, QStringLiteral("An HLS resource is missing or failed integrity validation"));
            writeError(guardedSocket, 502);
            return;
        }
        writeVerifiedBytes(guardedSocket,
                           std::move(*resource),
                           method,
                           contentTypeForPath(relativePath),
                           requestHeaders);
    });
    if (reply) {
        connect(socket, &QTcpSocket::disconnected, reply, [reply]() {
            if (reply->isRunning()) {
                reply->abort();
            }
        });
    }
}

void EncryptedHlsPlaybackProxy::wireReply(QNetworkReply* reply, const ServerConfig& server)
{
    auto* timeout = new QTimer(reply);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, reply, [reply]() {
        reply->abort();
    });
    timeout->start(requestTimeoutMs);
    connect(reply, &QNetworkReply::downloadProgress, timeout, [timeout] { timeout->start(requestTimeoutMs); });
    connect(reply, &QNetworkReply::finished, timeout, &QTimer::stop);

    auto* deadline = new QTimer(reply);
    deadline->setSingleShot(true);
    connect(deadline, &QTimer::timeout, reply, [reply] { reply->abort(); });
    deadline->start(15 * 60 * 1000);
    connect(reply, &QNetworkReply::finished, deadline, &QTimer::stop);

    connect(reply,
            &QNetworkReply::sslErrors,
            reply,
            [reply, allowSelfSigned = server.trustSelfSignedCertificate](const QList<QSslError>& errors) {
        SelfSignedTlsPolicy::apply(reply, errors, allowSelfSigned);
    });
}
