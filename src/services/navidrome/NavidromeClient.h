#pragma once

#include "models/ServerConfig.h"

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QUrl>
#include <expected>
#include <functional>

class NavidromeClient final : public QObject {
    Q_OBJECT
public:
    using Params = QList<QPair<QString, QString>>;
    using Result = std::expected<QJsonObject, QString>;
    using Callback = std::function<void(Result)>;
    void configure(ServerConfig server, QString password);
    void reset();
    void request(const QString& endpoint, const Params& params, Callback done);
    void artwork(const QString& id, std::function<void(QByteArray)> done);
    QUrl streamUrl(const QString& id) const;
    const ServerConfig& server() const { return m_server; }

signals:
    void traffic(qint64 bytes);

private:
    QUrl url(const QString& endpoint, Params params) const;
    void send(const QUrl& url, const QByteArray& form, int limit, std::function<void(QByteArray, int)> done);
    ServerConfig m_server;
    QString m_password;
    quint64 m_generation = 0;
    QNetworkAccessManager m_network;
};
