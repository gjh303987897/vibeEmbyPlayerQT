#include "services/webdav/WebDavMediaProbe.h"

#include "services/encryptedhls/EncryptedHlsPackager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

namespace {
constexpr qsizetype maximumProbeOutputBytes = 1 * 1024 * 1024;
QString stringValue(const QJsonObject& object, const char* key)
{
    const auto value = object.value(QLatin1String(key));
    return value.isString() ? value.toString() : QString {};
}

qint64 integerValue(const QJsonObject& object, const char* key)
{
    const auto value = object.value(QLatin1String(key));
    if (value.isDouble()) return static_cast<qint64>(value.toDouble());
    return value.toString().toLongLong();
}

bool isHdrStream(const QJsonObject& stream)
{
    const auto transfer = stringValue(stream, "color_transfer").toLower();
    const auto primaries = stringValue(stream, "color_primaries").toLower();
    return transfer.contains(QStringLiteral("smpte2084")) ||
           transfer.contains(QStringLiteral("arib-std-b67")) ||
           primaries.contains(QStringLiteral("bt2020"));
}
}

WebDavMediaProbe::WebDavMediaProbe(WebDavPlaybackProxy& proxy, QObject* parent)
    : QObject(parent), m_proxy(proxy)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(8'000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (!m_process) return;
        m_process->setProperty("probeTimedOut", true);
        m_process->kill();
    });
}

WebDavMediaProbe::~WebDavMediaProbe()
{
    cancel();
}

void WebDavMediaProbe::probe(const ServerConfig& server,
                             const QString& password,
                             const QUrl& remoteUrl,
                             const QString& canonicalUrl,
                             const QString& revision,
                             Callback callback)
{
    if (!remoteUrl.isValid() || canonicalUrl.isEmpty() || !callback) return;

    if (m_active && m_activeRequest.canonicalUrl == canonicalUrl &&
        m_activeRequest.revision == revision) return;
    for (const auto& request : m_queue) {
        if (request.canonicalUrl == canonicalUrl && request.revision == revision) return;
    }

    // Keep only a short visible-window tail. Older rows will be requested again
    // when they become visible, while rapid scrolling cannot grow this queue.
    if (m_queue.size() >= 12) m_queue.pop_front();
    m_queue.push_back(Request { server, password, remoteUrl, canonicalUrl, revision,
                                std::move(callback) });
    if (!m_active) startNext();
}

void WebDavMediaProbe::cancel()
{
    ++m_generation;
    m_timeout.stop();
    m_queue.clear();
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        // cancel() is also used during AppViewModel destruction, when a queued
        // deleteLater() may never be delivered. Wait briefly so ffprobe cannot
        // outlive the owning process or keep the local proxy stream open.
        m_process->waitForFinished(1'000);
        delete m_process;
        m_process = nullptr;
    }
    if (!m_activeStreamId.isEmpty()) m_proxy.revoke(m_activeStreamId);
    m_activeStreamId.clear();
    m_active = false;
    m_activeRequest = {};
}

QString WebDavMediaProbe::locateFfprobe()
{
#if defined(Q_OS_WIN)
    constexpr auto name = "ffprobe.exe";
#else
    constexpr auto name = "ffprobe";
#endif
    const auto ffmpeg = EncryptedHlsPackager::locateFfmpegExecutable();
    if (!ffmpeg.isEmpty()) {
        const auto companion = QDir(QFileInfo(ffmpeg).absolutePath()).filePath(QLatin1String(name));
        if (QFileInfo(companion).isExecutable()) return QFileInfo(companion).absoluteFilePath();
    }
    const auto bundled = QDir(QCoreApplication::applicationDirPath()).filePath(QLatin1String(name));
    if (QFileInfo(bundled).isExecutable()) return QFileInfo(bundled).absoluteFilePath();
    return QStandardPaths::findExecutable(QLatin1String(name));
}

WebDavMediaProbeResult WebDavMediaProbe::parse(const QByteArray& payload,
                                               int exitCode,
                                               QProcess::ExitStatus exitStatus,
                                               const QByteArray& diagnostics)
{
    WebDavMediaProbeResult result;
    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        result.state = diagnostics.contains("timed out") ? QStringLiteral("timeout")
                                                            : QStringLiteral("failed");
        result.error = QString::fromLocal8Bit(diagnostics).trimmed().left(512);
        return result;
    }
    const auto document = QJsonDocument::fromJson(payload);
    if (!document.isObject()) {
        result.state = QStringLiteral("failed");
        result.error = QStringLiteral("ffprobe returned invalid JSON");
        return result;
    }
    const auto root = document.object();
    const auto streams = root.value(QStringLiteral("streams")).toArray();
    for (const auto& value : streams) {
        const auto stream = value.toObject();
        const auto type = stringValue(stream, "codec_type");
        if (type == QStringLiteral("video")) {
            if (result.videoCodec.isEmpty()) {
                result.videoCodec = stringValue(stream, "codec_name");
                result.width = static_cast<int>(integerValue(stream, "width"));
                result.height = static_cast<int>(integerValue(stream, "height"));
                result.bitrate = integerValue(stream, "bit_rate");
            }
            result.hdr = result.hdr || isHdrStream(stream);
        } else if (type == QStringLiteral("audio")) {
            ++result.audioTrackCount;
            if (result.audioCodec.isEmpty()) result.audioCodec = stringValue(stream, "codec_name");
            if (result.bitrate <= 0) result.bitrate = integerValue(stream, "bit_rate");
        } else if (type == QStringLiteral("subtitle")) {
            ++result.subtitleTrackCount;
        }
        if (result.durationSeconds <= 0) {
            const auto duration = stringValue(stream, "duration").toDouble();
            if (duration > 0) result.durationSeconds = static_cast<qint64>(duration + 0.5);
        }
    }
    const auto format = root.value(QStringLiteral("format")).toObject();
    const auto formatDuration = stringValue(format, "duration").toDouble();
    if (formatDuration > 0) result.durationSeconds = static_cast<qint64>(formatDuration + 0.5);
    if (result.bitrate <= 0) result.bitrate = integerValue(format, "bit_rate");
    result.width = std::max(0, result.width);
    result.height = std::max(0, result.height);
    result.state = streams.isEmpty() ? QStringLiteral("failed") : QStringLiteral("ready");
    if (result.state == QStringLiteral("failed")) result.error = QStringLiteral("No media streams found");
    return result;
}

void WebDavMediaProbe::startNext()
{
    if (m_active || m_queue.empty()) return;
    m_activeRequest = std::move(m_queue.front());
    m_queue.pop_front();
    m_active = true;
    const auto generation = m_generation;
    const auto ffprobe = locateFfprobe();
    if (ffprobe.isEmpty()) {
        finish(WebDavMediaProbeResult { .state = QStringLiteral("unavailable"),
                                        .error = QStringLiteral("ffprobe is not available") });
        return;
    }

    const auto localUrl = m_proxy.streamUrlFor(m_activeRequest.server, m_activeRequest.password,
                                               m_activeRequest.remoteUrl);
    if (!localUrl.isValid()) {
        finish(WebDavMediaProbeResult { .state = QStringLiteral("failed"),
                                        .error = QStringLiteral("Unable to create local WebDAV probe stream") });
        return;
    }
    m_activeStreamId = localUrl.path().section(QLatin1Char('/'), 1, 1);
    m_process = new QProcess(this);
    connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, generation](int exitCode, QProcess::ExitStatus status) {
        if (generation != m_generation || !m_process) return;
        const auto payload = m_process->readAllStandardOutput();
        const auto diagnostics = m_process->readAllStandardError();
        m_timeout.stop();
        auto result = parse(payload, exitCode, status, diagnostics);
        if (m_process->property("probeTimedOut").toBool()) {
            result.state = QStringLiteral("timeout");
            result.error = QStringLiteral("Media probe timed out");
        } else if (m_process->property("probeOutputLimit").toBool()) {
            result.state = QStringLiteral("failed");
            result.error = QStringLiteral("ffprobe output exceeded the safety limit");
        }
        finish(result);
    });
    connect(m_process, &QProcess::errorOccurred, this, [this, generation](QProcess::ProcessError) {
        if (generation != m_generation || !m_process) return;
        finish(WebDavMediaProbeResult { .state = QStringLiteral("failed"),
                                        .error = m_process->errorString() });
    });
    connect(m_process, &QProcess::readyReadStandardOutput, this, [this, generation] {
        if (generation != m_generation || !m_process) return;
        if (m_process->bytesAvailable() > maximumProbeOutputBytes) {
            m_process->setProperty("probeOutputLimit", true);
            m_process->kill();
        }
    });
    m_process->start(ffprobe, {
        QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-print_format"), QStringLiteral("json"),
        QStringLiteral("-show_format"), QStringLiteral("-show_streams"),
        QStringLiteral("-probesize"), QStringLiteral("4194304"),
        QStringLiteral("-analyzeduration"), QStringLiteral("3000000"),
        localUrl.toString()
    }, QIODevice::ReadOnly);
    m_timeout.start();
}

void WebDavMediaProbe::finish(const WebDavMediaProbeResult& result)
{
    if (!m_active) return;
    m_timeout.stop();
    if (m_process) {
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }
    if (!m_activeStreamId.isEmpty()) m_proxy.revoke(m_activeStreamId);
    m_activeStreamId.clear();
    const auto request = std::move(m_activeRequest);
    m_active = false;
    if (request.callback) request.callback(request.canonicalUrl, request.revision, result);
    startNext();
}
