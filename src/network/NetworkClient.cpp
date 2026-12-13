#include "network/NetworkClient.h"
#include "network/SelfSignedTlsPolicy.h"
#include "utils/AppLogger.h"

#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <utility>

void NetworkClient::cancelRequests()
{
    for (auto* reply : m_manager.findChildren<QNetworkReply*>()) reply->abort();
}

namespace {
constexpr auto requestTimeoutMs = 30000;

NetworkError makeReplyError(QNetworkReply* reply)
{
    const auto statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (statusCode >= 400) {
        return {
            .kind = NetworkErrorKind::Http,
            .message = QStringLiteral("HTTP %1").arg(statusCode),
            .httpStatus = statusCode,
        };
    }

    return {
        .kind = NetworkErrorKind::Transport,
        .message = reply->errorString(),
        .httpStatus = statusCode,
    };
}
}

NetworkClient::NetworkClient(QObject* parent)
    : QObject(parent)
{
}

void NetworkClient::preconnect(const QUrl& url, bool allowSelfSigned)
{
    if (!url.isValid() || url.host().isEmpty()) {
        return;
    }

    const auto scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("https")) {
        // Keep the explicit self-signed policy on the actual request.  A
        // speculative TLS connection cannot use the per-reply exception.
        if (!allowSelfSigned) {
            m_manager.connectToHostEncrypted(url.host(), static_cast<quint16>(url.port(443)));
        }
    } else if (scheme == QStringLiteral("http")) {
        m_manager.connectToHost(url.host(), static_cast<quint16>(url.port(80)));
    }
}

void NetworkClient::get(const QUrl& url,
                        const QHash<QByteArray, QByteArray>& headers,
                        bool allowSelfSigned,
                        NetworkCallback callback)
{
    send(QNetworkAccessManager::GetOperation, url, headers, {}, allowSelfSigned, std::move(callback));
}

void NetworkClient::postJson(const QUrl& url,
                             const QHash<QByteArray, QByteArray>& headers,
                             const QJsonObject& body,
                             bool allowSelfSigned,
                             NetworkCallback callback)
{
    send(QNetworkAccessManager::PostOperation,
         url,
         headers,
         QJsonDocument(body).toJson(QJsonDocument::Compact),
         allowSelfSigned,
         std::move(callback));
}

void NetworkClient::deleteResource(const QUrl& url, const QHash<QByteArray, QByteArray>& headers,
                                   bool allowSelfSigned, NetworkCallback callback)
{
    send(QNetworkAccessManager::DeleteOperation, url, headers, {}, allowSelfSigned, std::move(callback));
}

void NetworkClient::send(QNetworkAccessManager::Operation operation,
                         const QUrl& url,
                         const QHash<QByteArray, QByteArray>& headers,
                         const QByteArray& body,
                         bool allowSelfSigned,
                         NetworkCallback callback)
{
    if (!url.isValid() || url.scheme().isEmpty() || url.host().isEmpty()) {
        callback(std::unexpected(NetworkError {
            .kind = NetworkErrorKind::InvalidUrl,
            .message = QStringLiteral("Invalid server URL"),
        }));
        return;
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("vibePlayerQT/0.1"));
    for (auto it = headers.cbegin(); it != headers.cend(); ++it) {
        request.setRawHeader(it.key(), it.value());
    }

    QNetworkReply* reply = nullptr;
    switch (operation) {
    case QNetworkAccessManager::GetOperation:
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
        reply = m_manager.get(request);
        break;
    case QNetworkAccessManager::DeleteOperation:
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        reply = m_manager.deleteResource(request);
        break;
    case QNetworkAccessManager::PostOperation:
        // Do not turn authentication POSTs into GETs or forward their body to
        // another origin. A redirect needs a corrected server URL.
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        reply = m_manager.post(request, body);
        break;
    default:
        callback(std::unexpected(NetworkError {
            .kind = NetworkErrorKind::Transport,
            .message = QStringLiteral("Unsupported network operation"),
        }));
        return;
    }

    reply->setProperty("requestBodyBytes", body.size());

    auto* timeout = new QTimer(reply);
    timeout->setSingleShot(true);
    QObject::connect(timeout, &QTimer::timeout, reply, [reply]() {
        reply->setProperty("requestTimedOut", true);
        reply->abort();
    });
    timeout->start(requestTimeoutMs);
    QObject::connect(reply, &QNetworkReply::finished, timeout, &QTimer::stop);

    QObject::connect(reply, &QNetworkReply::sslErrors, reply, [reply, allowSelfSigned](const QList<QSslError>& errors) {
        if (!SelfSignedTlsPolicy::allows(errors, allowSelfSigned)) {
            return;
        }

        AppLogger::warning(QStringLiteral("network"),
                           QStringLiteral("Accepting a self-signed issuer for explicitly trusted server %1")
                               .arg(reply->url().host()));
        reply->ignoreSslErrors(errors);
    });

    QObject::connect(reply, &QNetworkReply::finished, reply, [this, reply, operation, callback = std::move(callback)]() mutable {
        const auto statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto responseBody = reply->readAll();
        const auto requestBytes = reply->property("requestBodyBytes").toLongLong();
        emit networkTrafficSample(responseBody.size(), requestBytes);

        if (reply->error() != QNetworkReply::NoError) {
            auto error = makeReplyError(reply);
            if (reply->error() == QNetworkReply::OperationCanceledError) {
                const bool timedOut = reply->property("requestTimedOut").toBool();
                error.kind = timedOut ? NetworkErrorKind::Timeout : NetworkErrorKind::Canceled;
                error.message = timedOut ? QStringLiteral("Network request timed out") : QStringLiteral("Canceled");
            }
            callback(std::unexpected(error));
            reply->deleteLater();
            return;
        }

        if (operation != QNetworkAccessManager::GetOperation && statusCode >= 300 && statusCode < 400) {
            callback(std::unexpected(NetworkError {NetworkErrorKind::Http,
                QStringLiteral("Write endpoint redirected; configure the final server URL"), statusCode}));
            reply->deleteLater();
            return;
        }
        if (statusCode >= 400) {
            callback(std::unexpected(NetworkError {
                .kind = NetworkErrorKind::Http,
                .message = QStringLiteral("HTTP %1").arg(statusCode),
                .httpStatus = statusCode,
            }));
            reply->deleteLater();
            return;
        }

        NetworkResponse response;
        response.statusCode = statusCode;
        response.body = responseBody;

        const auto rawHeaders = reply->rawHeaderPairs();
        for (const auto& header : rawHeaders) {
            response.headers.insert(header.first, header.second);
        }

        callback(std::move(response));
        reply->deleteLater();
    });
}
