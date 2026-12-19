#include "services/webdav/WebDavCoverCache.h"

#include "utils/AppLogger.h"
#include "viewmodels/WebDavItemListModel.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QNetworkReply>

#include <algorithm>

namespace {
constexpr int maxConcurrentCoverDownloads = 4;
constexpr qint64 maxCoverBytes = 4 * 1024 * 1024; // 4 MiB, aligned with Navidrome cover cap.

QString sanitizedExtension(const QUrl& url)
{
    const auto suffix = QFileInfo(url.path()).suffix().toLower();
    if (suffix == QStringLiteral("jpg") || suffix == QStringLiteral("jpeg") ||
        suffix == QStringLiteral("png") || suffix == QStringLiteral("webp") ||
        suffix == QStringLiteral("gif") || suffix == QStringLiteral("bmp")) {
        return suffix;
    }
    return QStringLiteral("img");
}
}

WebDavCoverCache::WebDavCoverCache(WebDavClient& client, QObject* parent)
    : QObject(parent)
    , m_client(client)
{
}

WebDavCoverCache::~WebDavCoverCache()
{
    clear();
}

void WebDavCoverCache::configure(const ServerConfig& server, const QString& password)
{
    const bool serviceChanged = !m_configured || m_server.id != server.id;
    m_server = server;
    m_password = password;
    m_configured = true;
    if (serviceChanged) {
        clear();
        m_configured = true;
        m_server = server;
        m_password = password;
    }
}

void WebDavCoverCache::cancelPending()
{
    ++m_generation;
    m_queue.clear();
    m_inFlight.clear();
    for (const auto& reply : m_activeReplies) {
        if (reply) {
            reply->abort();
        }
    }
    m_activeReplies.clear();
    m_activeJobs = 0;
}

void WebDavCoverCache::clear()
{
    cancelPending();
    m_cache.clear();
    m_folderCovers.clear();
    m_password.clear();
    m_configured = false;
}

QString WebDavCoverCache::cachedCover(const QUrl& remoteImageUrl) const
{
    if (!m_configured || !remoteImageUrl.isValid()) return {};
    const auto key = m_server.id + QLatin1Char('|') + WebDavItemListModel::canonicalUrlKey(remoteImageUrl);
    if (auto* file = m_cache.object(key)) {
        if (QFileInfo::exists(file->fileName())) {
            return QUrl::fromLocalFile(file->fileName()).toString();
        }
    }
    return {};
}

QStringList WebDavCoverCache::cachedFolderCovers(const QUrl& folderUrl, int maxCount) const
{
    const auto key = WebDavItemListModel::canonicalUrlKey(folderUrl);
    const auto list = m_folderCovers.value(key);
    QStringList valid;
    for (const auto& localUrl : list) {
        if (QFileInfo::exists(QUrl(localUrl).toLocalFile())) {
            valid.append(localUrl);
            if (valid.size() >= maxCount) break;
        }
    }
    return valid;
}

QString WebDavCoverCache::requestCover(const QUrl& remoteImageUrl, const QUrl& parentDirectoryUrl)
{
    if (!m_configured || !remoteImageUrl.isValid()) return {};
    const auto existing = cachedCover(remoteImageUrl);
    if (!existing.isEmpty()) {
        return existing;
    }
    const auto key = m_server.id + QLatin1Char('|') + WebDavItemListModel::canonicalUrlKey(remoteImageUrl);
    if (m_inFlight.contains(key)) {
        return {};
    }
    m_inFlight.insert(key);
    m_queue.push_back(PendingJob {
        .remoteUrl = remoteImageUrl,
        .parentDirectoryUrl = parentDirectoryUrl,
        .cacheKey = key,
        .generation = m_generation,
    });
    startNextJobs();
    return {};
}

void WebDavCoverCache::startNextJobs()
{
    while (m_activeJobs < maxConcurrentCoverDownloads && !m_queue.empty() && m_configured) {
        auto job = std::move(m_queue.front());
        m_queue.pop_front();
        if (job.generation != m_generation) {
            continue;
        }
        ++m_activeJobs;
        auto* reply = m_client.fetchBoundedBytes(
            m_server,
            m_password,
            job.remoteUrl,
            maxCoverBytes,
            [this, job](WebDavBytesResult result) {
                if (job.generation != m_generation) {
                    return;
                }
                m_activeJobs = std::max(0, m_activeJobs - 1);
                m_inFlight.remove(job.cacheKey);
                if (result && !result->isEmpty()) {
                    const auto ext = sanitizedExtension(job.remoteUrl);
                    auto temp = std::make_unique<QTemporaryFile>(
                        QDir::temp().filePath(QStringLiteral("vesper-webdav-cover-XXXXXX.") + ext));
                    if (temp->open() && temp->write(*result) == result->size()) {
                        temp->flush();
                        const auto filePath = temp->fileName();
                        temp->close();
                        // Validate image header before publishing to QML.
                        QImageReader reader(filePath);
                        if (reader.canRead()) {
                            const auto localUrl = QUrl::fromLocalFile(filePath).toString();
                            const int costKiB = std::max(256, static_cast<int>((result->size() + 1023) / 1024));
                            m_cache.insert(job.cacheKey, temp.release(), costKiB);
                            if (job.parentDirectoryUrl.isValid()) {
                                const auto folderKey = WebDavItemListModel::canonicalUrlKey(job.parentDirectoryUrl);
                                auto& covers = m_folderCovers[folderKey];
                                if (!covers.contains(localUrl)) {
                                    covers.append(localUrl);
                                    if (covers.size() > 4) covers.removeFirst();
                                }
                            }
                            emit coverReady(job.remoteUrl, localUrl);
                        }
                    }
                } else if (!result && result.error().kind != NetworkErrorKind::Canceled) {
                    AppLogger::warning(QStringLiteral("webdav"),
                                       QStringLiteral("WebDAV cover fetch skipped: %1").arg(result.error().message));
                }
                startNextJobs();
            });
        m_activeReplies.append(reply);
    }
}
