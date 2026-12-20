#pragma once

#include "models/ServerConfig.h"
#include "services/webdav/WebDavPlaybackProxy.h"

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QUrl>

#include <deque>
#include <functional>

struct WebDavMediaProbeResult final {
    QString state; // ready, unavailable, failed, timeout
    qint64 durationSeconds { 0 };
    int width { 0 };
    int height { 0 };
    QString videoCodec;
    QString audioCodec;
    qint64 bitrate { 0 };
    bool hdr { false };
    int audioTrackCount { 0 };
    int subtitleTrackCount { 0 };
    QString error;

    bool ready() const { return state == QStringLiteral("ready"); }
};

// Performs a bounded, on-demand ffprobe through the existing local WebDAV
// playback proxy. Credentials never reach the child process or QML. A single
// probe is intentionally active at a time so a large directory cannot create
// a process storm or retain multiple remote response buffers.
class WebDavMediaProbe final : public QObject {
    Q_OBJECT

public:
    using Callback = std::function<void(const QString& canonicalUrl,
                                        const QString& revision,
                                        const WebDavMediaProbeResult& result)>;

    explicit WebDavMediaProbe(WebDavPlaybackProxy& proxy, QObject* parent = nullptr);
    ~WebDavMediaProbe() override;

    void probe(const ServerConfig& server,
               const QString& password,
               const QUrl& remoteUrl,
               const QString& canonicalUrl,
               const QString& revision,
               Callback callback);
    void cancel();

private:
    struct Request {
        ServerConfig server;
        QString password;
        QUrl remoteUrl;
        QString canonicalUrl;
        QString revision;
        Callback callback;
    };

    void startNext();
    void finish(const WebDavMediaProbeResult& result);
    static QString locateFfprobe();
    static WebDavMediaProbeResult parse(const QByteArray& payload,
                                        int exitCode,
                                        QProcess::ExitStatus exitStatus,
                                        const QByteArray& diagnostics);

    WebDavPlaybackProxy& m_proxy;
    std::deque<Request> m_queue;
    Request m_activeRequest;
    QProcess* m_process { nullptr };
    QTimer m_timeout;
    QString m_activeStreamId;
    quint64 m_generation { 0 };
    bool m_active { false };
};
