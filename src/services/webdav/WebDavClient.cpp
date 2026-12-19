#include "services/webdav/WebDavClient.h"
#include "network/SelfSignedTlsPolicy.h"
#include <QCoreApplication>

#include "utils/AppLogger.h"

#include <QBuffer>
#include <QAuthenticator>
#include <QDateTime>
#include <QDomDocument>
#include <QFutureWatcher>
#include <QLocale>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimeZone>
#include <QTimer>
#include <QUrlQuery>
#include <QSet>
#include <QtConcurrentRun>

#include <algorithm>

void WebDavClient::cancelRequests()
{
    for (auto* reply : m_manager.findChildren<QNetworkReply*>()) reply->abort();
}

namespace {
constexpr auto requestTimeoutMs = 30000;

QString localName(const QDomElement& element)
{
    const auto name = element.localName();
    return name.isEmpty() ? element.tagName().section(QLatin1Char(':'), -1) : name;
}

QString childText(const QDomElement& parent, const QString& wanted)
{
    for (auto node = parent.firstChild(); !node.isNull(); node = node.nextSibling()) {
        const auto element = node.toElement();
        if (!element.isNull() && localName(element).compare(wanted, Qt::CaseInsensitive) == 0) {
            return element.text();
        }
    }
    return {};
}

void collectElementsByLocalName(const QDomNode& parent, const QString& wanted, QList<QDomElement>& elements)
{
    for (auto node = parent.firstChild(); !node.isNull(); node = node.nextSibling()) {
        const auto element = node.toElement();
        if (!element.isNull()) {
            if (localName(element).compare(wanted, Qt::CaseInsensitive) == 0) {
                elements.push_back(element);
            }
            collectElementsByLocalName(element, wanted, elements);
        }
    }
}

QDomElement childElement(const QDomElement& parent, const QString& wanted)
{
    for (auto node = parent.firstChild(); !node.isNull(); node = node.nextSibling()) {
        const auto element = node.toElement();
        if (!element.isNull() && localName(element).compare(wanted, Qt::CaseInsensitive) == 0) {
            return element;
        }
    }
    return {};
}

bool hasCollection(const QDomElement& prop)
{
    const auto resourceType = childElement(prop, QStringLiteral("resourcetype"));
    for (auto node = resourceType.firstChild(); !node.isNull(); node = node.nextSibling()) {
        const auto element = node.toElement();
        if (!element.isNull() && localName(element).compare(QStringLiteral("collection"), Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

QString decodedSegmentName(const QUrl& url)
{
    auto path = url.path();
    if (path.endsWith(QLatin1Char('/'))) {
        path.chop(1);
    }
    const auto segment = path.section(QLatin1Char('/'), -1);
    return QUrl::fromPercentEncoding(segment.toUtf8());
}

bool isVideoFile(const QString& name)
{
    const auto suffix = name.section(QLatin1Char('.'), -1).toLower();
    static const QSet<QString> extensions {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"), QStringLiteral("mov"),
        QStringLiteral("webm"), QStringLiteral("ts"), QStringLiteral("m2ts"), QStringLiteral("flv"),
        QStringLiteral("wmv"), QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("m4v"),
        QStringLiteral("3gp"), QStringLiteral("ogv"), QStringLiteral("m3u8s"), QStringLiteral("m3u8sp")
    };
    return extensions.contains(suffix);
}

bool isAudioFile(const QString& name)
{
    const auto suffix = name.section(QLatin1Char('.'), -1).toLower();
    static const QSet<QString> extensions {
        QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("m4a"), QStringLiteral("m4b"),
        QStringLiteral("aac"), QStringLiteral("ogg"), QStringLiteral("oga"), QStringLiteral("opus"),
        QStringLiteral("wav"), QStringLiteral("wma"), QStringLiteral("alac"), QStringLiteral("aiff"),
        QStringLiteral("aif"), QStringLiteral("ape"), QStringLiteral("mka"), QStringLiteral("weba"),
        QStringLiteral("amr")
    };
    return extensions.contains(suffix);
}

bool isSubtitleFile(const QString& name)
{
    const auto suffix = name.section(QLatin1Char('.'), -1).toLower();
    static const QSet<QString> extensions {
        QStringLiteral("srt"), QStringLiteral("ass"), QStringLiteral("ssa"), QStringLiteral("vtt"),
        QStringLiteral("sub"), QStringLiteral("idx"), QStringLiteral("sup"), QStringLiteral("smi"),
        QStringLiteral("sami"), QStringLiteral("lrc"), QStringLiteral("ttml"), QStringLiteral("dfxp")
    };
    return extensions.contains(suffix);
}

bool isImageFile(const QString& name, const QString& contentType)
{
    if (contentType.startsWith(QStringLiteral("image/"), Qt::CaseInsensitive)) {
        return true;
    }
    const auto suffix = name.section(QLatin1Char('.'), -1).toLower();
    static const QSet<QString> extensions {
        QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("webp"),
        QStringLiteral("gif"), QStringLiteral("bmp"), QStringLiteral("avif"), QStringLiteral("heic"),
        QStringLiteral("heif"), QStringLiteral("svg"), QStringLiteral("tif"), QStringLiteral("tiff")
    };
    return extensions.contains(suffix);
}

QString classifyItemCategory(const WebDavItem& item)
{
    if (item.directory) return QStringLiteral("folder");
    if (item.encryptedHls) return QStringLiteral("encrypted");
    if (item.playable) return QStringLiteral("video");
    if (item.audioPlayable) return QStringLiteral("audio");
    if (isSubtitleFile(item.name)) return QStringLiteral("subtitle");
    if (isImageFile(item.name, item.contentType)) return QStringLiteral("image");
    return QStringLiteral("file");
}

qint64 parseLastModifiedEpochMs(const QString& raw)
{
    const auto trimmed = raw.trimmed();
    if (trimmed.isEmpty()) {
        return -1;
    }
    // RFC 2822 / HTTP-date (standard WebDAV getlastmodified format).
    auto dt = QDateTime::fromString(trimmed, Qt::RFC2822Date);
    if (!dt.isValid()) {
        dt = QDateTime::fromString(trimmed, Qt::ISODateWithMs);
    }
    if (!dt.isValid()) {
        dt = QDateTime::fromString(trimmed, Qt::ISODate);
    }
    if (!dt.isValid()) {
        // Handle HTTP-date without timezone suffix or single-digit day.
        static const QLocale cLocale(QLocale::C);
        dt = cLocale.toDateTime(trimmed, QStringLiteral("ddd, dd MMM yyyy HH:mm:ss 'GMT'"));
        if (dt.isValid()) {
            dt.setTimeZone(QTimeZone::utc());
        }
    }
    return dt.isValid() ? dt.toMSecsSinceEpoch() : -1;
}

QUrl resolvedUrl(const QUrl& baseUrl, const QString& href)
{
    const auto hrefUrl = QUrl::fromEncoded(href.toUtf8());
    if (hrefUrl.isRelative()) {
        return baseUrl.resolved(hrefUrl);
    }
    return hrefUrl;
}

QString normalizedPath(QUrl url)
{
    auto path = url.path(QUrl::FullyDecoded);
    if (path.endsWith(QLatin1Char('/')) && path.size() > 1) {
        path.chop(1);
    }
    return path;
}

WebDavListResult parseList(const QByteArray& body, const QUrl& baseUrl, bool includeSelf = false)
{
    QDomDocument document;
    if (!document.setContent(body)) {
        return std::unexpected(NetworkError {NetworkErrorKind::Parse, QStringLiteral("Invalid WebDAV XML response")});
    }
    if (localName(document.documentElement()).compare(QStringLiteral("multistatus"), Qt::CaseInsensitive) != 0)
        return std::unexpected(NetworkError {NetworkErrorKind::Parse, QStringLiteral("WebDAV response is not a multistatus document")});

    const auto basePath = normalizedPath(baseUrl);
    std::vector<WebDavItem> items;
    QList<QDomElement> responses;
    collectElementsByLocalName(document, QStringLiteral("response"), responses);
    for (const auto& response : responses) {
        const auto href = childText(response, QStringLiteral("href"));
        if (href.isEmpty()) {
            continue;
        }

        auto itemUrl = resolvedUrl(baseUrl, href);
        const auto itemPath = normalizedPath(itemUrl);
        if (!includeSelf && itemPath == basePath) {
            continue;
        }

        auto propstat = childElement(response, QStringLiteral("propstat"));
        for (auto node = response.firstChild(); !node.isNull(); node = node.nextSibling()) {
            const auto candidate = node.toElement();
            if (candidate.isNull() || localName(candidate).compare(QStringLiteral("propstat"), Qt::CaseInsensitive) != 0) {
                continue;
            }
            const auto status = childText(candidate, QStringLiteral("status"));
            if (status.contains(QStringLiteral(" 200 ")) || status.endsWith(QStringLiteral(" 200 OK"))) {
                propstat = candidate;
                break;
            }
        }
        const auto prop = childElement(propstat, QStringLiteral("prop"));
        const auto isDirectory = hasCollection(prop);
        auto name = childText(prop, QStringLiteral("displayname")).trimmed();
        if (name.isEmpty()) {
            name = decodedSegmentName(itemUrl);
        }

        WebDavItem item;
        item.name = name;
        item.url = itemUrl;
        item.relativePath = name;
        item.contentType = childText(prop, QStringLiteral("getcontenttype"));
        item.lastModified = childText(prop, QStringLiteral("getlastmodified"));
        item.lastModifiedEpochMs = parseLastModifiedEpochMs(item.lastModified);
        item.etag = childText(prop,QStringLiteral("getetag"));
        item.directory = isDirectory;
        item.playable = !isDirectory && isVideoFile(name);
        item.encryptedHls = !isDirectory && (name.endsWith(QStringLiteral(".m3u8s"), Qt::CaseInsensitive) ||
                                             name.endsWith(QStringLiteral(".m3u8sp"), Qt::CaseInsensitive));
        item.audioPlayable = !isDirectory &&
            (isAudioFile(name) || item.contentType.startsWith(QStringLiteral("audio/"), Qt::CaseInsensitive));
        item.category = classifyItemCategory(item);

        bool ok = false;
        const auto size = childText(prop, QStringLiteral("getcontentlength")).toLongLong(&ok);
        item.size = ok ? size : -1;
        items.push_back(std::move(item));
    }

    std::sort(items.begin(), items.end(), [](const WebDavItem& left, const WebDavItem& right) {
        if (left.directory != right.directory) {
            return left.directory;
        }
        return left.name.localeAwareCompare(right.name) < 0;
    });
    return items;
}

QByteArray propfindBody()
{
    return QByteArrayLiteral(R"(<?xml version="1.0" encoding="utf-8" ?>
<D:propfind xmlns:D="DAV:">
  <D:prop>
    <D:displayname/>
    <D:resourcetype/>
    <D:getcontentlength/>
    <D:getcontenttype/>
    <D:getlastmodified/>
    <D:getetag/>
    <D:quota-available-bytes/>
    <D:quota-used-bytes/>
  </D:prop>
</D:propfind>)");
}

QByteArray quotaPropfindBody()
{
    return QByteArrayLiteral(R"(<?xml version="1.0" encoding="utf-8" ?>
<D:propfind xmlns:D="DAV:">
  <D:prop>
    <D:quota-available-bytes/>
    <D:quota-used-bytes/>
  </D:prop>
</D:propfind>)");
}

WebDavQuotaResult parseQuota(const QByteArray& body)
{
    QDomDocument document;
    if (!document.setContent(body)) {
        return std::unexpected(NetworkError { NetworkErrorKind::Parse, QStringLiteral("Invalid WebDAV quota XML response") });
    }
    if (localName(document.documentElement()).compare(QStringLiteral("multistatus"), Qt::CaseInsensitive) != 0) {
        return std::unexpected(NetworkError { NetworkErrorKind::Parse, QStringLiteral("WebDAV quota response is not a multistatus document") });
    }
    WebDavQuota quota;
    QList<QDomElement> responses;
    collectElementsByLocalName(document, QStringLiteral("response"), responses);
    for (const auto& response : responses) {
        for (auto node = response.firstChild(); !node.isNull(); node = node.nextSibling()) {
            const auto candidate = node.toElement();
            if (candidate.isNull() || localName(candidate).compare(QStringLiteral("propstat"), Qt::CaseInsensitive) != 0) {
                continue;
            }
            const auto status = childText(candidate, QStringLiteral("status"));
            if (!status.contains(QStringLiteral(" 200 ")) && !status.endsWith(QStringLiteral(" 200 OK"))) {
                continue;
            }
            const auto prop = childElement(candidate, QStringLiteral("prop"));
            bool availOk = false;
            const auto avail = childText(prop, QStringLiteral("quota-available-bytes")).trimmed().toLongLong(&availOk);
            if (availOk && avail >= 0) {
                quota.availableBytes = avail;
            }
            bool usedOk = false;
            const auto used = childText(prop, QStringLiteral("quota-used-bytes")).trimmed().toLongLong(&usedOk);
            if (usedOk && used >= 0) {
                quota.usedBytes = used;
            }
        }
        if (quota.isValid()) {
            break;
        }
    }
    return quota;
}
}

WebDavClient::WebDavClient(QObject* parent)
    : QObject(parent)
{
    connect(&m_manager, &QNetworkAccessManager::authenticationRequired, this, [](QNetworkReply* reply, QAuthenticator* authenticator) {
        const auto username = reply->property("webdavUsername").toString();
        const auto password = reply->property("webdavPassword").toString();
        authenticator->setUser(username);
        authenticator->setPassword(password);
    });
}

void WebDavClient::preconnect(const QUrl& url, bool allowSelfSigned)
{
    if (!url.isValid() || url.host().isEmpty()) {
        return;
    }

    const auto scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("https")) {
        if (!allowSelfSigned) {
            m_manager.connectToHostEncrypted(url.host(), static_cast<quint16>(url.port(443)));
        }
    } else if (scheme == QStringLiteral("http")) {
        m_manager.connectToHost(url.host(), static_cast<quint16>(url.port(80)));
    }
}

void WebDavClient::listDirectory(const ServerConfig& server,
                                 const QString& password,
                                 const QUrl& directoryUrl,
                                 std::function<void(WebDavListResult)> callback)
{
    QNetworkRequest request(directoryUrl);
    configureRequest(request, server, password);
    request.setRawHeader("Depth", "1");
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/xml; charset=utf-8"));

    auto* body = new QBuffer(this);
    body->setData(propfindBody());
    body->open(QIODevice::ReadOnly);
    auto* reply = m_manager.sendCustomRequest(request, QByteArrayLiteral("PROPFIND"), body);
    body->setParent(reply);
    reply->setProperty("webdavUsername", server.username);
    reply->setProperty("webdavPassword", password);
    wireReply(reply, server);

    connect(reply, &QNetworkReply::finished, reply, [this, reply, server, directoryUrl, callback = std::move(callback)]() mutable {
        auto body = reply->readAll();
        emit networkTrafficSample(server.id, server.name, serviceTypeToString(server.serviceType), body.size(), propfindBody().size());
        if (reply->error() != QNetworkReply::NoError) {
            callback(std::unexpected(WebDavClient::replyError(reply)));
            reply->deleteLater();
            return;
        }

        const auto bodySize = body.size();
        reply->deleteLater();

        // Large WebDAV directories can contain thousands of XML response
        // nodes.  DOM construction, item mapping, and locale-aware sorting
        // must not block the Qt Quick render thread while the page opens.
        struct ParsedDirectoryPayload {
            WebDavListResult items;
            WebDavQuota quota;
        };
        auto* watcher = new QFutureWatcher<ParsedDirectoryPayload>(this);
        connect(watcher, &QFutureWatcherBase::finished, watcher,
                [this, watcher, directoryUrl, serverId = server.id, bodySize, callback = std::move(callback)]() mutable {
            auto payload = watcher->future().takeResult();
            if (payload.quota.isValid()) {
                emit quotaDiscovered(serverId, payload.quota);
            }
            if (payload.items && payload.items->empty()) {
                AppLogger::warning(QStringLiteral("webdav"),
                                   QStringLiteral("PROPFIND returned no visible items for %1, bodyBytes=%2")
                                       .arg(directoryUrl.toString(), QString::number(bodySize)));
            }
            watcher->deleteLater();
            watcher->setParent(QCoreApplication::instance());
            callback(std::move(payload.items));
        });
        watcher->setFuture(QtConcurrent::run(
            [body = std::move(body), directoryUrl]() {
                ParsedDirectoryPayload payload;
                payload.items = parseList(body, directoryUrl);
                if (auto quota = parseQuota(body); quota && quota->isValid()) {
                    payload.quota = *quota;
                }
                return payload;
            }));
    });
}

void WebDavClient::statItem(const ServerConfig& server,
                            const QString& password,
                            const QUrl& itemUrl,
                            std::function<void(WebDavItemResult)> callback)
{
    QNetworkRequest request(itemUrl);
    configureRequest(request, server, password);
    request.setRawHeader("Depth", "0");
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/xml; charset=utf-8"));

    auto* body = new QBuffer(this);
    body->setData(propfindBody());
    body->open(QIODevice::ReadOnly);
    auto* reply = m_manager.sendCustomRequest(request, QByteArrayLiteral("PROPFIND"), body);
    body->setParent(reply);
    reply->setProperty("webdavUsername", server.username);
    reply->setProperty("webdavPassword", password);
    wireReply(reply, server);

    connect(reply, &QNetworkReply::finished, reply, [this, reply, server, itemUrl, callback = std::move(callback)]() mutable {
        const auto body = reply->readAll();
        emit networkTrafficSample(server.id, server.name, serviceTypeToString(server.serviceType), body.size(), propfindBody().size());
        if (reply->error() != QNetworkReply::NoError) {
            callback(std::unexpected(WebDavClient::replyError(reply)));
            reply->deleteLater();
            return;
        }
        auto parsed = parseList(body, itemUrl, true);
        if (!parsed) {
            callback(std::unexpected(parsed.error()));
        } else if (parsed->empty()) {
            WebDavItem item;
            item.name = decodedSegmentName(itemUrl);
            item.url = itemUrl;
            item.directory = itemUrl.path().endsWith(QLatin1Char('/'));
            item.playable = !item.directory && isVideoFile(item.name);
            item.encryptedHls = !item.directory && (item.name.endsWith(QStringLiteral(".m3u8s"), Qt::CaseInsensitive) ||
                                                    item.name.endsWith(QStringLiteral(".m3u8sp"), Qt::CaseInsensitive));
            item.audioPlayable = !item.directory &&
                (isAudioFile(item.name) || item.contentType.startsWith(QStringLiteral("audio/"), Qt::CaseInsensitive));
            item.category = classifyItemCategory(item);
            callback(std::move(item));
        } else {
            callback(std::move(parsed->front()));
        }
        reply->deleteLater();
    });
}

std::expected<QUrl, QString> WebDavClient::childDirectoryUrl(const QUrl& parentUrl, const QString& name)
{
    const auto folderName = name.trimmed();
    if (folderName.isEmpty() || folderName == QStringLiteral(".") || folderName == QStringLiteral("..") ||
        folderName.contains(QLatin1Char('/')) || folderName.contains(QLatin1Char('\\')) ||
        std::ranges::any_of(folderName, [](QChar character) {
            return character.unicode() < 0x20 || character.unicode() == 0x7f;
        })) {
        return std::unexpected(QStringLiteral("Enter a single folder name without path separators or control characters"));
    }
    if (!parentUrl.isValid() || parentUrl.host().isEmpty() ||
        (parentUrl.scheme() != QStringLiteral("http") && parentUrl.scheme() != QStringLiteral("https"))) {
        return std::unexpected(QStringLiteral("The WebDAV parent directory URL is invalid"));
    }

    auto url = parentUrl;
    auto path = url.path(QUrl::FullyEncoded);
    if (!path.endsWith(QLatin1Char('/'))) path += QLatin1Char('/');
    path += QString::fromLatin1(QUrl::toPercentEncoding(folderName)) + QLatin1Char('/');
    // Preserve the parent's escapes and encode the name as one URL segment.
    url.setPath(path, QUrl::StrictMode);
    return url;
}

void WebDavClient::createDirectory(const ServerConfig& server,
                                   const QString& password,
                                   const QUrl& directoryUrl,
                                   std::function<void(WebDavVoidResult)> callback)
{
    QNetworkRequest request(directoryUrl);
    configureRequest(request, server, password);
    auto* reply = m_manager.sendCustomRequest(request, QByteArrayLiteral("MKCOL"));
    reply->setProperty("webdavUsername", server.username);
    reply->setProperty("webdavPassword", password);
    wireReply(reply, server);

    connect(reply, &QNetworkReply::finished, reply, [this, reply, server, callback = std::move(callback)]() mutable {
        const auto body = reply->readAll();
        emit networkTrafficSample(server.id, server.name, serviceTypeToString(server.serviceType), body.size(), 0);
        const auto statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // A user-requested new folder must fail when its URL already exists.
        // RFC 4918 defines 201 as success and 405 as an already-mapped resource.
        if (reply->error() != QNetworkReply::NoError || statusCode != 201) {
            auto error = WebDavClient::replyError(reply);
            if (reply->error() == QNetworkReply::NoError) {
                error = { NetworkErrorKind::Http, QStringLiteral("HTTP %1").arg(statusCode), statusCode };
            }
            callback(std::unexpected(std::move(error)));
            reply->deleteLater();
            return;
        }
        callback({});
        reply->deleteLater();
    });
}

void WebDavClient::fetchQuota(const ServerConfig& server,
                              const QString& password,
                              const QUrl& directoryUrl,
                              std::function<void(WebDavQuotaResult)> callback)
{
    QNetworkRequest request(directoryUrl);
    configureRequest(request, server, password);
    request.setRawHeader("Depth", "0");
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/xml; charset=utf-8"));

    auto* body = new QBuffer(this);
    body->setData(quotaPropfindBody());
    body->open(QIODevice::ReadOnly);
    auto* reply = m_manager.sendCustomRequest(request, QByteArrayLiteral("PROPFIND"), body);
    body->setParent(reply);
    reply->setProperty("webdavUsername", server.username);
    reply->setProperty("webdavPassword", password);
    wireReply(reply, server);

    connect(reply, &QNetworkReply::finished, reply, [this, reply, server, callback = std::move(callback)]() mutable {
        const auto payload = reply->readAll();
        emit networkTrafficSample(server.id, server.name, serviceTypeToString(server.serviceType),
                                  payload.size(), quotaPropfindBody().size());
        if (reply->error() != QNetworkReply::NoError) {
            callback(std::unexpected(WebDavClient::replyError(reply)));
            reply->deleteLater();
            return;
        }
        callback(parseQuota(payload));
        reply->deleteLater();
    });
}

QNetworkReply* WebDavClient::fetchBoundedBytes(const ServerConfig& server,
                                               const QString& password,
                                               const QUrl& url,
                                               qint64 maxBytes,
                                               std::function<void(WebDavBytesResult)> callback)
{
    QNetworkRequest request(url);
    configureRequest(request, server, password);
    auto* reply = m_manager.get(request);
    reply->setProperty("webdavUsername", server.username);
    reply->setProperty("webdavPassword", password);
    wireReply(reply, server);

    auto buffer = std::make_shared<QByteArray>();
    auto overflowed = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::readyRead, reply, [reply, buffer, overflowed, maxBytes]() {
        if (*overflowed) return;
        const auto chunk = reply->readAll();
        if (maxBytes > 0 && static_cast<qint64>(buffer->size()) + static_cast<qint64>(chunk.size()) > maxBytes) {
            *overflowed = true;
            buffer->clear();
            reply->abort();
            return;
        }
        buffer->append(chunk);
    });

    connect(reply, &QNetworkReply::finished, reply,
            [this, reply, server, buffer, overflowed, callback = std::move(callback)]() mutable {
        if (!*overflowed) {
            buffer->append(reply->readAll());
        }
        emit networkTrafficSample(server.id, server.name, serviceTypeToString(server.serviceType),
                                  buffer->size(), 0);
        if (*overflowed) {
            callback(std::unexpected(NetworkError { NetworkErrorKind::Parse, QStringLiteral("Remote resource exceeded size limit") }));
            reply->deleteLater();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            callback(std::unexpected(WebDavClient::replyError(reply)));
            reply->deleteLater();
            return;
        }
        callback(std::move(*buffer));
        reply->deleteLater();
    });
    return reply;
}

void WebDavClient::configureRequest(QNetworkRequest& request,
                                    const ServerConfig& server,
                                    const QString& password) const
{
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Vesper/0.1"));
    if (!server.username.isEmpty() && !password.isEmpty()) {
        const auto credentials = server.username.toUtf8() + QByteArrayLiteral(":") + password.toUtf8();
        request.setRawHeader("Authorization", QByteArrayLiteral("Basic ") + credentials.toBase64());
    }
}

void WebDavClient::mutate(const ServerConfig& server, const QString& password, Mutation operation,
                         const QUrl& source, const QUrl& destination, bool overwrite,
                         std::function<void(WebDavVoidResult)> callback)
{
    QNetworkRequest request(source);
    configureRequest(request,server,password);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    if (operation != Mutation::Remove) {
        request.setRawHeader("Destination",destination.toEncoded());
        request.setRawHeader("Overwrite",overwrite ? "T" : "F");
        request.setRawHeader("Depth","infinity");
    }
    const auto method = operation == Mutation::Remove ? QByteArray("DELETE") :
                        operation == Mutation::Move ? QByteArray("MOVE") : QByteArray("COPY");
    auto* reply = m_manager.sendCustomRequest(request,method);
    reply->setProperty("webdavUsername", server.username);
    reply->setProperty("webdavPassword", password);
    wireReply(reply,server);
    connect(reply,&QNetworkReply::finished,reply,[reply,callback = std::move(callback)]() mutable {
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // 207 may contain per-resource failures: never report it as unconditional success.
        if (reply->error() == QNetworkReply::NoError && (status == 200 || status == 201 || status == 204))
            callback({});
        else if (reply->error() != QNetworkReply::NoError) callback(std::unexpected(replyError(reply)));
        else callback(std::unexpected(NetworkError {NetworkErrorKind::Http,QStringLiteral("HTTP %1").arg(status),status}));
        reply->deleteLater();
    });
}

void WebDavClient::wireReply(QNetworkReply* reply, const ServerConfig& server)
{
    auto* timeout = new QTimer(reply);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, reply, [reply]() {
        reply->setProperty("requestTimedOut", true);
        reply->abort();
    });
    timeout->start(requestTimeoutMs);
    connect(reply, &QNetworkReply::finished, timeout, &QTimer::stop);

    connect(reply, &QNetworkReply::sslErrors, reply, [reply, allowSelfSigned = server.trustSelfSignedCertificate](const QList<QSslError>& errors) {
        SelfSignedTlsPolicy::apply(reply, errors, allowSelfSigned);
    });
}

NetworkError WebDavClient::replyError(QNetworkReply* reply)
{
    const auto statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (statusCode >= 400) {
        return {
            .kind = NetworkErrorKind::Http,
            .message = QStringLiteral("HTTP %1").arg(statusCode),
            .httpStatus = statusCode,
        };
    }
    const auto canceled = reply->error() == QNetworkReply::OperationCanceledError;
    const auto timeout = canceled && reply->property("requestTimedOut").toBool();
    return {
        .kind = timeout ? NetworkErrorKind::Timeout : canceled ? NetworkErrorKind::Canceled : NetworkErrorKind::Transport,
        .message = timeout ? QStringLiteral("Network request timed out") : canceled ? QStringLiteral("Canceled") : reply->errorString(),
        .httpStatus = statusCode,
    };
}
