#include "NavidromeClient.h"
#include "network/SelfSignedTlsPolicy.h"
#include "utils/AppLogger.h"

#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QUuid>
#include <QtConcurrentRun>

void NavidromeClient::configure(ServerConfig server, QString password)
{
    reset();
    m_server = std::move(server);
    m_password = std::move(password);
}

void NavidromeClient::reset()
{
    ++m_generation;
    for (auto* reply : m_network.findChildren<QNetworkReply*>()) {
        if (reply->isRunning()) reply->abort();
    }
    m_network.clearAccessCache();
    m_server = {};
    m_password.clear();
}

QUrl NavidromeClient::url(const QString& endpoint, Params params) const
{
    QUrl result(m_server.baseUrl);
    auto path = result.path(QUrl::FullyEncoded);
    if (!path.endsWith('/')) path += '/';
    result.setPath(path + "rest/" + endpoint + ".view", QUrl::StrictMode);
    // Subsonic 1.16.1 specifies UTF-8, a fresh salt and a lowercase MD5 digest.
    const auto salt = QUuid::createUuid().toString(QUuid::Id128);
    const auto token = QCryptographicHash::hash((m_password + salt).toUtf8(), QCryptographicHash::Md5).toHex();
    params += Params{{"u", m_server.username}, {"s", salt}, {"t", QString::fromLatin1(token)},
                     {"c", "Vesper"}, {"v", "1.16.1"}, {"f", "json"}};
    QUrlQuery query;
    for (const auto& [key, value] : params)
        query.addQueryItem(key, QString::fromLatin1(QUrl::toPercentEncoding(value)));
    result.setQuery(query);
    return result;
}

QUrl NavidromeClient::streamUrl(const QString& id) const
{
    return url("stream", {{"id", id}, {"format", "raw"}});
}

void NavidromeClient::send(const QUrl& target, const QByteArray& form, int limit, std::function<void(QByteArray, int)> done)
{
    QNetworkRequest req(target);
    req.setTransferTimeout(20000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    if (!form.isEmpty())
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    auto* reply = form.isEmpty() ? m_network.get(req) : m_network.post(req, form);
    connect(reply, &QNetworkReply::sslErrors, reply,
            [reply, trust = m_server.trustSelfSignedCertificate](const QList<QSslError>& errors) {
        SelfSignedTlsPolicy::apply(reply, errors, trust);
    });
    connect(reply, &QNetworkReply::readyRead, reply, [reply, limit] {
        if (reply->bytesAvailable() > limit) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, limit, generation = m_generation, done = std::move(done)] {
        reply->deleteLater();
        if (generation != m_generation) return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        emit traffic(reply->bytesAvailable());
        if (reply->error() != QNetworkReply::NoError || status != 200 || reply->bytesAvailable() > limit)
            done({}, status);
        else
            done(reply->readAll(), status);
    });
}

void NavidromeClient::request(const QString& endpoint, const Params& params, Callback done)
{
    // Qt transport error strings can include the entire signed query.
    AppLogger::info("navidrome", "Request " + endpoint);
    const int limit = endpoint == "getLyricsBySongId" ? 2 * 1024 * 1024 : 32 * 1024 * 1024;
    auto target = url(endpoint, params);
    QByteArray form;
    if (endpoint == "createPlaylist" || endpoint == "updatePlaylist" || endpoint == "deletePlaylist") {
        form = target.query(QUrl::FullyEncoded).toLatin1();
        target.setQuery(QString());
    }
    send(target, form, limit,
        [this, endpoint, done = std::move(done)](QByteArray bytes, int http) {
        auto* watcher = new QFutureWatcher<Result>(this);
        connect(watcher, &QFutureWatcherBase::finished, this,
                [this, watcher, generation = m_generation, endpoint, done = std::move(done)] {
            watcher->deleteLater();
            if (generation != m_generation) return;
            auto result = watcher->future().takeResult();
            if (!result) AppLogger::warning("navidrome", endpoint + " failed: " + result.error());
            done(std::move(result));
        });
        watcher->setFuture(QtConcurrent::run([bytes = std::move(bytes), http]() -> Result {
            if (http == 401) return std::unexpected(QString("auth"));
            if (http == 403) return std::unexpected(QString("forbidden"));
            if (bytes.isEmpty()) return std::unexpected(QString("network"));
            const auto root = QJsonDocument::fromJson(bytes).object().value("subsonic-response").toObject();
            if (root.value("status") == "ok") return root;
            const auto code = root.value("error").toObject().value("code").toInt();
            if (code >= 40 && code <= 44) return std::unexpected(QString("auth"));
            if (code == 50) return std::unexpected(QString("forbidden"));
            if (code == 70) return std::unexpected(QString("notFound"));
            return std::unexpected(QString("invalid"));
        }));
    });
}

void NavidromeClient::artwork(const QString& id, std::function<void(QByteArray)> done)
{
    send(url("getCoverArt", {{"id", id}, {"size", "512"}}), {}, 4 * 1024 * 1024,
        [done = std::move(done)](QByteArray bytes, int) { done(std::move(bytes)); });
}
