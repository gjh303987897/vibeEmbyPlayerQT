#include "services/webdav/EncryptedHlsPlaybackProxy.h"
#include "services/encryptedhls/EncryptedHlsTarContainer.h"
#include "services/webdav/AesGcmDecryptor.h"
#include "services/webdav/HlsManifestValidator.h"
#include "player/PlayerController.h"

#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <QStringDecoder>

#include <optional>
#include <clocale>

namespace {
bool writeFile(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray silentWave(int durationMs)
{
    constexpr int sampleRate = 8000;
    constexpr int bytesPerSample = 2; // 16-bit mono PCM
    constexpr int bytesPerSecond = sampleRate * bytesPerSample;
    const int dataSize = bytesPerSecond * durationMs / 1000;
    QByteArray wave("RIFF", 4);
    const auto number = [&](quint32 value, int bytes) {
        for (int i = 0; i < bytes; ++i) wave.append(char((value >> (8 * i)) & 255));
    };
    number(36 + dataSize, 4); wave += "WAVEfmt "; number(16, 4); number(1, 2); number(1, 2);
    number(sampleRate, 4); number(bytesPerSecond, 4); number(bytesPerSample, 2); number(16, 2);
    wave += "data"; number(dataSize, 4); wave += QByteArray(dataSize, '\0');
    return wave;
}

QByteArray identifierBytes(char value = 'A')
{
    return QByteArray(TsslPackage::identifierLength, value);
}

class FakeWebDavServer final : public QObject {
public:
    explicit FakeWebDavServer(QObject* parent = nullptr)
        : QObject(parent)
    {
        connect(&server, &QTcpServer::newConnection, this, [this]() {
            while (auto* socket = server.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer]() {
                    buffer->append(socket->readAll());
                    if (!buffer->contains("\r\n\r\n")) {
                        return;
                    }
                    const auto requestLine = buffer->split('\n').front().trimmed().split(' ');
                    const auto path = requestLine.size() >= 2 ? requestLine.at(1) : QByteArray();
                    const auto lower = buffer->toLower();
                    const auto rangeHeaderAt = lower.indexOf("range:");
                    const auto rangeMatch = rangeHeaderAt >= 0
                        ? QRegularExpression(QStringLiteral("bytes=(\\d+)-(\\d*)"))
                              .match(QString::fromLatin1(buffer->mid(rangeHeaderAt)))
                        : QRegularExpressionMatch();
                    QByteArray body;
                    if (rangeMatch.hasMatch()) {
                        const auto offset = rangeMatch.captured(1).toLongLong();
                        starts.append(offset);
                        ends.append(rangeMatch.captured(2).toLongLong());
                        if (offset == holdOffset) {
                            held = socket;
                            return;
                        }
                        if (offset == failOffset) {
                            failOffset = -1;
                            failFirstRequests = 1;
                        }
                    }
                    int status = 200;
                    QByteArray extraHeaders;
                    // Emulate a throttling server: the first N requests fail
                    // outright (503), later ones succeed. Reproduces the
                    // intermittent preview blanks users saw with concurrency.
                    if (failFirstRequests > 0) {
                        --failFirstRequests;
                        socket->write("HTTP/1.1 503 Slow Down\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                        socket->disconnectFromHost();
                        ++requestCount;
                        return;
                    }
                    QByteArray full;
                    if (path.startsWith("/index.m3u8s")) {
                        full = manifest;
                    } else if (path.endsWith(".m3u8sp")) {
                        full = container;
                    } else if (path.startsWith("/segment.ts")) {
                        full = encryptedSegment;
                        if (tamperSegment) {
                            full.back() ^= 0x01;
                        }
                    }
                    if (full.isEmpty()) {
                        status = 404;
                    } else if (supportsRange && rangeMatch.hasMatch()) {
                        // Serve exactly one bounded range like a conforming
                        // WebDAV server; the listing preview path depends on
                        // 206 responses to avoid full-manifest downloads.
                        const auto start = rangeMatch.captured(1).toLongLong();
                        auto end = rangeMatch.captured(2).isEmpty()
                            ? full.size() - 1
                            : std::min(rangeMatch.captured(2).toLongLong(), full.size() - 1);
                        if (start >= full.size() || end < start) {
                            status = 416;
                        } else {
                            status = 206;
                            body = full.mid(static_cast<int>(start), static_cast<int>(end - start + 1));
                            extraHeaders = "Content-Range: bytes " + QByteArray::number(start) + '-' +
                                QByteArray::number(end) + '/' + QByteArray::number(full.size()) + "\r\n";
                            if (!contentRangeOverride.isEmpty()) extraHeaders = "Content-Range: " + contentRangeOverride + "\r\n";
                        }
                    } else {
                        body = full;
                    }
                    if (path.endsWith(".m3u8sp")) {
                        extraHeaders += changeEtag && lower.contains("if-match:")
                            ? "ETag: \"test-container-v2\"\r\n" : "ETag: \"test-container-v1\"\r\n";
                    }
                    socket->write("HTTP/1.1 " + QByteArray::number(status) +
                                  (status == 200 ? " OK\r\n" : status == 206 ? " Partial Content\r\n" : " Not Found\r\n"));
                    socket->write("Content-Length: " + QByteArray::number(body.size()) + "\r\n");
                    socket->write(extraHeaders);
                    socket->write("Connection: close\r\n\r\n");
                    socket->write(body);
                    socket->disconnectFromHost();
                    ++requestCount;
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
            }
        });
    }

    bool listen()
    {
        return server.listen(QHostAddress::LocalHost, 0);
    }

    QUrl manifestUrl() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/index.m3u8s").arg(server.serverPort()));
    }

    QUrl containerUrl() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/movie.m3u8sp").arg(server.serverPort()));
    }

    QTcpServer server;
    QByteArray manifest {
        QByteArrayLiteral("#EXTM3U\n#M3U8S-IDENTIFIER:") + identifierBytes() +
        QByteArrayLiteral("\n#EXT-X-VERSION:3\n#EXTINF:4.0,\nsegment.ts\n#EXT-X-ENDLIST\n")
    };
    QByteArray encryptedSegment {
        QByteArray::fromHex("000102030405060708090a0b0c0d0e0f") +
        QByteArray::fromHex("2202c30440943e4df9df8f7a75d44dca38dc0ac547ebbc31646a1e86c2") +
        QByteArray::fromHex("4607c2b2d88008a628da3a3f92378a13")
    };
    QByteArray container;
    QByteArray contentRangeOverride;
    QList<qint64> starts, ends;
    qint64 holdOffset { -1 };
    qint64 failOffset { -1 };
    QPointer<QTcpSocket> held;
    bool changeEtag { false };
    bool tamperSegment { false };
    bool supportsRange { true };
    int failFirstRequests { 0 };
    int requestCount { 0 };
};

struct HttpResponse {
    int status { 0 };
    QByteArray body;
};

HttpResponse get(const QUrl& url, const QByteArray& range = {}, bool head = false)
{
    QNetworkAccessManager manager;
    QEventLoop loop;
    QNetworkRequest request(url);
    if (!range.isEmpty()) {
        request.setRawHeader(QByteArrayLiteral("Range"), range);
    }
    auto* reply = head ? manager.head(request) : manager.get(request);
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(5000);
    loop.exec();
    const HttpResponse response {
        .status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
        .body = reply->readAll(),
    };
    reply->deleteLater();
    return response;
}
}

class EncryptedHlsPlaybackProxyTest final : public QObject {
    Q_OBJECT

private slots:
    void subsecondResumeStartsAtTheRequestedPosition();
    void headlessAudioCapturesEmbeddedCover();
    void rejectsOverflowingContentRange_data();
    void rejectsOverflowingContentRange();
    void shutsDownFromPlaybackCallback_data();
    void shutsDownFromPlaybackCallback();
    void playerInitializesWithNonCNumericLocale();
    void remoteIdentifierPreviewIsResolvedWithoutTssl();
    void remoteMetadataRestoresSourceFileNameWithTssl();
    void previewUsesSingleRangedProbeAndCachesResult();
    void remoteContainerPreviewAndPrefetch();
    void largeIndexReadsOnlyMissingBytes();
    void containerPreviewSurvivesOversizedManifestWithUtf8Head();
    void containerPreviewReportsErrorWithoutRangeSupport();
    void previewRetriesTransientFailuresAndCachesNothingOnFailure();
    void previewFallsBackToFullReadWithoutRangeSupport();
    void verifiedPlaintextIsServedAndTamperedTagIsRejected();
    void localPackageRestoresSourceNameAndVerifiesSegments();
    void largeLocalContainerStreamsToSlowClient();
    void localEncryptedPlaybackLimitsReadAheadAndRestoresNetworkDefaults();
    void mismatchedIdentifierIsRejectedBeforePlayback();
};

void EncryptedHlsPlaybackProxyTest::subsecondResumeStartsAtTheRequestedPosition()
{
    QTemporaryDir temporary;
    const auto path = temporary.filePath("resume.wav");
    QVERIFY(writeFile(path, silentWave(10000)));
    PlayerController player;
    QVERIFY(player.initializeHeadless());
    double firstPosition = -1;
    connect(&player, &PlayerController::playbackStateChanged, &player, [&] {
        if (firstPosition < 0 && player.position() > 0) firstPosition = player.position();
    });
    player.playUrl(QUrl::fromLocalFile(path).toString(), 0.35);
    QTRY_VERIFY_WITH_TIMEOUT(firstPosition >= 0, 3000);
    QVERIFY2(firstPosition >= 0.34, qPrintable(QString::number(firstPosition)));
}

void EncryptedHlsPlaybackProxyTest::headlessAudioCapturesEmbeddedCover()
{
    const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
    if (ffmpeg.isEmpty()) QSKIP("FFmpeg is required to generate the embedded-cover fixture");
    QTemporaryDir temporary;
    QImage image(32, 32, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(temporary.filePath("cover.png")));
    QProcess encoder;
    encoder.setWorkingDirectory(temporary.path());
    encoder.start(ffmpeg, {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                          "sine=duration=4", "-i", "cover.png", "-map", "0:a", "-map", "1:v",
                          "-c:a", "libmp3lame", "-c:v", "mjpeg", "-disposition:v", "attached_pic", "cover.mp3"});
    QVERIFY(encoder.waitForFinished(10000));
    QCOMPARE(encoder.exitCode(), 0);
    QVERIFY(QFile::remove(temporary.filePath("cover.png")));
    PlayerController player;
    QVERIFY(player.initializeHeadless(true));
    player.playUrl(QUrl::fromLocalFile(temporary.filePath("cover.mp3")).toString());
    QTRY_VERIFY_WITH_TIMEOUT(!player.audioCoverUrl().isEmpty(), 4000);
    const auto coverPath = player.audioCoverUrl().toLocalFile();
    const QImage decoded(coverPath);
    QCOMPARE(decoded.size(), QSize(32, 32));
    QVERIFY(decoded.pixelColor(0, 0).red() > 200);
    player.stop();
    QVERIFY(player.audioCoverUrl().isEmpty());
    QVERIFY(!QFileInfo::exists(coverPath));
    QTest::qWait(700);
    QVERIFY(player.audioCoverUrl().isEmpty());
}

void EncryptedHlsPlaybackProxyTest::playerInitializesWithNonCNumericLocale()
{
    const QByteArray previousLocale = std::setlocale(LC_NUMERIC, nullptr);
    const auto restoreLocale = qScopeGuard([&]() { std::setlocale(LC_NUMERIC, previousLocale.constData()); });
    bool nonCLocaleAvailable = false;
    for (const auto* locale : { "de_DE.UTF-8", "fr_FR.UTF-8", "en_US.UTF-8", "German_Germany.1252" }) {
        if (std::setlocale(LC_NUMERIC, locale)) {
            nonCLocaleAvailable = true;
            break;
        }
    }
    if (!nonCLocaleAvailable) QSKIP("No non-C numeric locale is installed");
    QVERIFY(QByteArray(std::setlocale(LC_NUMERIC, nullptr)) != QByteArrayLiteral("C"));
    PlayerController player;
    QSignalSpy errors(&player, &PlayerController::errorOccurred);
    QVERIFY(player.initializeHeadless());
    QCOMPARE(QByteArray(std::setlocale(LC_NUMERIC, nullptr)), QByteArrayLiteral("C"));
    QVERIFY(errors.isEmpty());
}

void EncryptedHlsPlaybackProxyTest::rejectsOverflowingContentRange_data()
{
    QTest::addColumn<QByteArray>("range");
    QTest::newRow("start") << QByteArray("bytes 9223372036854775808-0/1");
    QTest::newRow("end") << QByteArray("bytes 0-9223372036854775808/1");
    QTest::newRow("total") << QByteArray("bytes 0-0/9223372036854775808");
}

void EncryptedHlsPlaybackProxyTest::rejectsOverflowingContentRange()
{
    QFETCH(QByteArray, range);
    QTemporaryDir temporary;
    TsslStore store(temporary.filePath("store"));
    EncryptedHlsPlaybackProxy proxy(store);
    FakeWebDavServer origin;
    QVERIFY(origin.listen());
    origin.container = "x";
    origin.contentRangeOverride = range;
    ServerConfig server; server.serviceType = ServiceType::WebDAV;
    server.baseUrl = origin.containerUrl().adjusted(QUrl::RemoveFilename).toString();
    std::optional<EncryptedHlsPrepareResult> result;
    proxy.prepareStream(server, {}, origin.containerUrl(), [&](auto value) { result = std::move(value); });
    QTRY_VERIFY(result.has_value());
    QVERIFY(!*result);
    QVERIFY2(result->error().contains("Content-Range"), qPrintable(result->error()));
}

void EncryptedHlsPlaybackProxyTest::shutsDownFromPlaybackCallback_data()
{
    QTest::addColumn<QString>("signal");
    QTest::newRow("state") << QString("state");
    QTest::newRow("ended") << QString("ended");
    QTest::newRow("error") << QString("error");
}

void EncryptedHlsPlaybackProxyTest::shutsDownFromPlaybackCallback()
{
    QFETCH(QString, signal);
    QTemporaryDir temporary;
    // mpv coalesces time-pos updates. Keep the state fixture playing beyond
    // the wait budget so a delayed event drain cannot miss progress at EOF.
    constexpr int callbackTimeoutMs = 5000;
    const auto path = temporary.filePath("silence.wav");
    if (signal != "error") {
        QVERIFY(writeFile(path, silentWave(signal == "state" ? 2 * callbackTimeoutMs : 500)));
    }
    PlayerController player;
    QVERIFY(player.initializeHeadless());
    bool closed = false;
    const auto shutdown = [&] {
        if (closed) return;
        closed = true;
        player.shutdown();
    };
    if (signal == "state") connect(&player, &PlayerController::playbackStateChanged, &player, [&] {
        if (player.position() > 0) shutdown();
    });
    if (signal == "ended") connect(&player, &PlayerController::playbackEnded, &player, shutdown);
    if (signal == "error") connect(&player, &PlayerController::errorOccurred, &player, shutdown);
    player.playUrl(QUrl::fromLocalFile(signal == "error" ? temporary.filePath("missing.wav") : path).toString());
    QTRY_VERIFY_WITH_TIMEOUT(closed, callbackTimeoutMs);
    QTest::qWait(100);
    QVERIFY(player.initializeHeadless());
    player.shutdown();
}

void EncryptedHlsPlaybackProxyTest::remoteIdentifierPreviewIsResolvedWithoutTssl()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    FakeWebDavServer origin;
    QVERIFY(origin.listen());

    TsslStore store(temporary.filePath(QStringLiteral("store")));
    EncryptedHlsPlaybackProxy proxy(store);
    ServerConfig server;
    server.id = QStringLiteral("preview-webdav");
    server.name = QStringLiteral("Preview WebDAV");
    server.baseUrl = origin.manifestUrl().adjusted(QUrl::RemoveFilename).toString();
    server.serviceType = ServiceType::WebDAV;

    std::optional<EncryptedHlsIdentifierPreviewResult> resolved;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    proxy.resolveIdentifierPreview(server, {}, origin.manifestUrl(),
                                   [&](EncryptedHlsIdentifierPreviewResult result) {
        resolved.emplace(std::move(result));
        loop.quit();
    });
    timer.start(5000);
    loop.exec();

    QVERIFY(resolved.has_value());
    if (!resolved->has_value()) {
        QFAIL(qPrintable(resolved->error()));
    }
    QCOMPARE((**resolved).identifier, QStringLiteral("AAAAAAAAAAAAAAAA...AAAAAAAAAAAA"));
    QVERIFY((**resolved).sourceFileName.isEmpty());
}

void EncryptedHlsPlaybackProxyTest::remoteMetadataRestoresSourceFileNameWithTssl()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    FakeWebDavServer origin;
    QVERIFY(origin.listen());

    const auto identifier = identifierBytes('S');
    const auto sourceFileName = QStringLiteral("Remote Original Movie.mkv");
    const auto sourceNameKey = QByteArray(32, '\x35');
    const auto sourceNameIv = QByteArray(16, '\x17');
    const auto encryptedSourceName = AesGcmDecryptor::encryptAuthenticatedData(
        sourceFileName.toUtf8(),
        sourceNameKey,
        sourceNameIv,
        TsslPackage::sourceFileNameAuthenticatedData(identifier));
    QVERIFY(encryptedSourceName.has_value());

    const QByteArray plainManifest =
        "#EXTM3U\n#EXT-X-VERSION:3\n#EXTINF:4.0,\nsegment.ts\n#EXT-X-ENDLIST\n";
    auto manifest = HlsManifestValidator::insertM3u8sIdentifier(plainManifest, identifier);
    QVERIFY(manifest.has_value());
    manifest = HlsManifestValidator::insertEncryptedSourceFileName(*manifest, *encryptedSourceName);
    QVERIFY(manifest.has_value());
    origin.manifest = *manifest;

    TsslStore store(temporary.filePath(QStringLiteral("store")));
    const TsslPackage package {
        .version = 3,
        .identifier = identifier,
        .rootManifestDigest = QCryptographicHash::hash(*manifest, QCryptographicHash::Sha256),
        .encryptedSourceFileName = *encryptedSourceName,
        .sourceFileNameKey = sourceNameKey,
        .segmentKeys = {
            { QStringLiteral("segment.ts"), QByteArray(32, '\x42') },
        },
    };
    QVERIFY(store.savePackage(package).has_value());
    EncryptedHlsPlaybackProxy proxy(store);
    ServerConfig server;
    server.id = QStringLiteral("metadata-webdav");
    server.name = QStringLiteral("Metadata WebDAV");
    server.baseUrl = origin.manifestUrl().adjusted(QUrl::RemoveFilename).toString();
    server.serviceType = ServiceType::WebDAV;

    std::optional<EncryptedHlsIdentifierPreviewResult> resolved;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    proxy.resolveIdentifierPreview(server, {}, origin.manifestUrl(),
                                   [&](EncryptedHlsIdentifierPreviewResult result) {
        resolved.emplace(std::move(result));
        loop.quit();
    });
    timer.start(5000);
    loop.exec();

    QVERIFY(resolved.has_value());
    if (!resolved->has_value()) {
        QFAIL(qPrintable(resolved->error()));
    }
    QCOMPARE((**resolved).identifier, QStringLiteral("SSSSSSSSSSSSSSSS...SSSSSSSSSSSS"));
    QCOMPARE((**resolved).sourceFileName, sourceFileName);
}

void EncryptedHlsPlaybackProxyTest::remoteContainerPreviewAndPrefetch()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QByteArray id = identifierBytes('R');
    const QByteArray nameKey(32, '\x42');
    auto name = AesGcmDecryptor::encryptAuthenticatedData(
        "Original.mkv", nameKey, QByteArray(16, '\x19'), TsslPackage::sourceFileNameAuthenticatedData(id));
    QVERIFY(name);
    // Deliberately different from alphabetical TAR order.
    auto manifest = HlsManifestValidator::insertM3u8sIdentifier(
        "#EXTM3U\n#EXTINF:2,\nz.ts\n#EXTINF:2,\na.ts\n#EXTINF:2,\nb.ts\n#EXT-X-ENDLIST\n", id);
    QVERIFY(manifest);
    manifest = HlsManifestValidator::insertEncryptedSourceFileName(*manifest, *name);
    QVERIFY(manifest);
    QVERIFY(writeFile(temp.filePath("index.m3u8s"), *manifest));
    QHash<QString, QByteArray> keys;
    for (const auto& path : QStringList { "z.ts", "a.ts", "b.ts" }) {
        auto encrypted = AesGcmDecryptor::encryptTsSegment(path.toUtf8() + QByteArray(24000, 'x'));
        QVERIFY(encrypted);
        QVERIFY(writeFile(temp.filePath(path), encrypted->bytes));
        keys.insert(path, encrypted->key);
    }
    QFile file(temp.filePath("movie.m3u8sp"));
    auto index = EncryptedHlsTarContainer::build(temp.path(), file.fileName(), "index.m3u8s");
    QVERIFY(index);
    QVERIFY(file.open(QIODevice::ReadOnly));
    FakeWebDavServer origin;
    origin.container = file.readAll();
    QVERIFY(origin.listen());
    ServerConfig server;
    server.serviceType = ServiceType::WebDAV;
    server.baseUrl = origin.containerUrl().adjusted(QUrl::RemoveFilename).toString();
    const auto digest = QCryptographicHash::hash(*manifest, QCryptographicHash::Sha256);
    TsslStore store(temp.filePath("store"));
    QVERIFY(store.savePackage(TsslPackage {
        .version = 4, .containerFormat = "m3u8sp-tar-index-v1",
        .containerIndexSha256 = index->sha256, .containerLength = file.size(),
        .identifier = id, .rootManifestDigest = digest, .encryptedSourceFileName = *name,
        .sourceFileNameKey = nameKey, .segmentKeys = keys,
    }));
    EncryptedHlsPlaybackProxy proxy(store);
    const auto standard = origin.containerUrl().resolved(
        QUrl("m3u8s_" + QString::fromLatin1(digest.toHex()) + "_2.m3u8sp"));
    QList<EncryptedHlsIdentifierPreviewResult> previews;
    const auto collect = [&](auto value) { previews.append(std::move(value)); };
    proxy.resolveIdentifierPreview(server, {}, standard, "rev", collect, file.size());
    QTRY_COMPARE(previews.size(), 1);
    QVERIFY(previews.last());
    QCOMPARE(previews.last()->sourceFileName, "Original.mkv");
    QCOMPARE(origin.requestCount, 0);
    proxy.resolveIdentifierPreview(server, {}, standard, "rev", collect, file.size() + 1);
    QTRY_COMPARE(previews.size(), 2);
    QCOMPARE(origin.requestCount, 1);
    for (int i = 0; i < 2; ++i)
        proxy.resolveIdentifierPreview(server, {}, origin.containerUrl(), "rev", collect, file.size());
    QTRY_COMPARE(previews.size(), 4);
    QCOMPARE(origin.requestCount, 2);
    QVERIFY(previews.last());
    QCOMPARE(previews.last()->sourceFileName, "Original.mkv");
    server.username = "other";
    proxy.resolveIdentifierPreview(server, {}, origin.containerUrl(), "rev", collect, file.size());
    QTRY_COMPARE(previews.size(), 5);
    QCOMPARE(origin.requestCount, 3);

    std::optional<EncryptedHlsPrepareResult> result;
    proxy.prepareStream(server, {}, standard, [&](auto value) { result.emplace(std::move(value)); });
    QTRY_VERIFY(result.has_value());
    if (!*result) QFAIL(qPrintable(result->error()));
    QCOMPARE(origin.requestCount, 4);
    QCOMPARE(origin.ends.last(), 65535);
    const auto url = (**result).url;
    QCOMPARE(proxy.remoteBytesPerSecond((**result).sessionId), 0);
    const auto first = url.resolved(QUrl("z.ts"));
    const auto second = url.resolved(QUrl("a.ts"));
    const auto last = url.resolved(QUrl("b.ts"));
    const auto secondOffset = index->entry("a.ts")->dataOffset;
    const auto lastOffset = index->entry("b.ts")->dataOffset;
    QSignalSpy failures(&proxy, &EncryptedHlsPlaybackProxy::streamFailed);
    QCOMPARE(get(first, {}, true).status, 200);
    QCOMPARE(origin.starts.count(secondOffset), 0);
    QVERIFY(get(first).body.startsWith("z.ts"));
    QTRY_COMPARE(origin.starts.count(secondOffset), 1);
    QVERIFY(get(second).body.startsWith("a.ts"));
    QTRY_COMPARE(origin.starts.count(lastOffset), 1);
    QCOMPARE(origin.starts.count(secondOffset), 1);
    QVERIFY(get(last).body.startsWith("b.ts"));
    QCOMPARE(origin.starts.count(lastOffset), 1);
    QTRY_VERIFY(proxy.remoteBytesPerSecond((**result).sessionId) > 0);
    QTRY_COMPARE(proxy.remoteBytesPerSecond((**result).sessionId), 0);

    origin.failOffset = secondOffset;
    QCOMPARE(get(first).status, 200);
    QTRY_COMPARE(origin.starts.count(secondOffset), 2);
    QCOMPARE(get(second).status, 200);
    QCOMPARE(origin.starts.count(secondOffset), 3);
    QVERIFY(failures.isEmpty());

    origin.holdOffset = secondOffset;
    QCOMPARE(get(first).status, 200);
    QTRY_VERIFY(origin.held);
    QCOMPARE(get(last).status, 200);
    QTRY_VERIFY(!origin.held);
    QCOMPARE(get(first).status, 200);
    QTRY_VERIFY(origin.held);
    proxy.revoke((**result).sessionId);
    QCOMPARE(proxy.remoteBytesPerSecond((**result).sessionId), -1);
    QTRY_VERIFY(!origin.held);
    QVERIFY(failures.isEmpty());

    QVERIFY(store.deleteByRootDigest(digest));
    proxy.invalidatePreviewCache();
    proxy.resolveIdentifierPreview(server, {}, standard, "rev", collect, file.size());
    QTRY_COMPARE(previews.size(), 6);
    QVERIFY(previews.last());
    QVERIFY(previews.last()->sourceFileName.isEmpty());
    QCOMPARE(previews.last()->identifier, "RRRRRRRRRRRRRRRR...RRRRRRRRRRRR");
}

void EncryptedHlsPlaybackProxyTest::largeIndexReadsOnlyMissingBytes()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    FakeWebDavServer origin;
    QVERIFY(origin.listen());
    QVERIFY(writeFile(temp.filePath("index.m3u8s"), origin.manifest));
    for (int i = 0; i < 500; ++i)
        QVERIFY(writeFile(temp.filePath(QString(80, 's') + QString::number(i) + ".ts"), "x"));
    QFile file(temp.filePath("movie.m3u8sp"));
    auto index = EncryptedHlsTarContainer::build(temp.path(), file.fileName(), "index.m3u8s");
    QVERIFY(index);
    QVERIFY(index->serialized.size() > 65536);
    QVERIFY(file.open(QIODevice::ReadOnly));
    origin.container = file.readAll();
    TsslStore store(temp.filePath("store"));
    EncryptedHlsPlaybackProxy proxy(store);
    ServerConfig server;
    server.serviceType = ServiceType::WebDAV;
    server.baseUrl = origin.containerUrl().adjusted(QUrl::RemoveFilename).toString();
    std::optional<EncryptedHlsIdentifierPreviewResult> preview;
    proxy.resolveIdentifierPreview(server, {}, origin.containerUrl(), [&](auto value) { preview.emplace(std::move(value)); });
    QTRY_VERIFY(preview.has_value());
    if (!*preview) QFAIL(qPrintable(preview->error()));
    QCOMPARE(origin.requestCount, 3);
    QCOMPARE(origin.starts[1], 65536);
    QCOMPARE(origin.ends[1], 511 + index->serialized.size());
    QCOMPARE(origin.starts[2], index->entry("index.m3u8s")->dataOffset);
    origin.changeEtag = true;
    std::optional<EncryptedHlsPrepareResult> result;
    proxy.prepareStream(server, {}, origin.containerUrl(), [&](auto value) { result.emplace(std::move(value)); });
    QTRY_VERIFY(result.has_value());
    QVERIFY(!*result);
    QVERIFY(result->error().contains("ETag"));
}

void EncryptedHlsPlaybackProxyTest::previewUsesSingleRangedProbeAndCachesResult()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    FakeWebDavServer origin;
    QVERIFY(origin.listen());

    TsslStore store(temporary.filePath(QStringLiteral("store")));
    EncryptedHlsPlaybackProxy proxy(store);
    ServerConfig server;
    server.id = QStringLiteral("ranged-webdav");
    server.name = QStringLiteral("Ranged WebDAV");
    server.baseUrl = origin.manifestUrl().adjusted(QUrl::RemoveFilename).toString();
    server.serviceType = ServiceType::WebDAV;

    const auto resolve = [&] {
        std::optional<EncryptedHlsIdentifierPreviewResult> resolved;
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        proxy.resolveIdentifierPreview(server, {}, origin.manifestUrl(), QStringLiteral("42|now"),
                                       [&](EncryptedHlsIdentifierPreviewResult result) {
            resolved.emplace(std::move(result));
            loop.quit();
        });
        timer.start(5000);
        loop.exec();
        return resolved;
    };

    const auto first = resolve();
    QVERIFY(first.has_value());
    if (!first->has_value()) {
        QFAIL(qPrintable(first->error()));
    }
    QCOMPARE((**first).identifier, QStringLiteral("AAAAAAAAAAAAAAAA...AAAAAAAAAAAA"));
    // A conforming ranged server must see exactly one request per uncached
    // preview: the 16 KiB head window, never a second full-manifest fetch.
    QCOMPARE(origin.requestCount, 1);

    const auto second = resolve();
    QVERIFY(second.has_value());
    QVERIFY(second->has_value());
    // Same URL + revision: served from the preview cache without traffic.
    QCOMPARE(origin.requestCount, 1);
}

void EncryptedHlsPlaybackProxyTest::previewFallsBackToFullReadWithoutRangeSupport()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    FakeWebDavServer origin;
    origin.supportsRange = false;
    QVERIFY(origin.listen());

    TsslStore store(temporary.filePath(QStringLiteral("store")));
    EncryptedHlsPlaybackProxy proxy(store);
    ServerConfig server;
    server.id = QStringLiteral("plain-webdav");
    server.name = QStringLiteral("Plain WebDAV");
    server.baseUrl = origin.manifestUrl().adjusted(QUrl::RemoveFilename).toString();
    server.serviceType = ServiceType::WebDAV;

    std::optional<EncryptedHlsIdentifierPreviewResult> resolved;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    proxy.resolveIdentifierPreview(server, {}, origin.manifestUrl(), QString {},
                                   [&](EncryptedHlsIdentifierPreviewResult result) {
        resolved.emplace(std::move(result));
        loop.quit();
    });
    timer.start(5000);
    loop.exec();

    // Servers that answer ranged requests with 200 must still resolve the
    // preview through the historical whole-manifest path.
    QVERIFY(resolved.has_value());
    if (!resolved->has_value()) {
        QFAIL(qPrintable(resolved->error()));
    }
    QCOMPARE((**resolved).identifier, QStringLiteral("AAAAAAAAAAAAAAAA...AAAAAAAAAAAA"));
}

void EncryptedHlsPlaybackProxyTest::verifiedPlaintextIsServedAndTamperedTagIsRejected()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    FakeWebDavServer origin;
    QVERIFY(origin.listen());

    const auto key = QByteArray::fromHex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    const TsslPackage package {
        .identifier = identifierBytes(),
        .rootManifestDigest = QCryptographicHash::hash(origin.manifest, QCryptographicHash::Sha256),
        .segmentKeys = {
            { QStringLiteral("segment.ts"), key },
        },
    };
    const auto sourcePath = temporary.filePath(QStringLiteral("source.tssl"));
    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(package.toJson()), package.toJson().size());
    source.close();

    TsslStore store(temporary.filePath(QStringLiteral("store")));
    QVERIFY(store.restoreFromFile(sourcePath).has_value());
    EncryptedHlsPlaybackProxy proxy(store);
    ServerConfig server;
    server.id = QStringLiteral("test-webdav");
    server.name = QStringLiteral("Test WebDAV");
    server.baseUrl = origin.manifestUrl().adjusted(QUrl::RemoveFilename).toString();
    server.serviceType = ServiceType::WebDAV;

    std::optional<EncryptedHlsPrepareResult> prepared;
    QEventLoop prepareLoop;
    QTimer prepareTimer;
    prepareTimer.setSingleShot(true);
    connect(&prepareTimer, &QTimer::timeout, &prepareLoop, &QEventLoop::quit);
    proxy.prepareStream(server, {}, origin.manifestUrl(), [&](EncryptedHlsPrepareResult result) {
        prepared.emplace(std::move(result));
        prepareLoop.quit();
    });
    prepareTimer.start(5000);
    prepareLoop.exec();

    QVERIFY(prepared.has_value());
    if (!prepared->has_value()) {
        QFAIL(qPrintable(prepared->error()));
    }
    const auto rootResponse = get((**prepared).url);
    QCOMPARE(rootResponse.status, 200);
    QCOMPARE(rootResponse.body, origin.manifest);

    const auto segmentUrl = (**prepared).url.resolved(QUrl(QStringLiteral("segment.ts")));
    const auto segmentResponse = get(segmentUrl);
    QCOMPARE(segmentResponse.status, 200);
    QCOMPARE(segmentResponse.body, QByteArrayLiteral("Encrypted TS payload for TSSL"));

    const auto rangeResponse = get(segmentUrl, QByteArrayLiteral("bytes=10-15"));
    QCOMPARE(rangeResponse.status, 206);
    QCOMPARE(rangeResponse.body, QByteArrayLiteral("TS pay"));

    origin.tamperSegment = true;
    const auto tamperedResponse = get(segmentUrl, QByteArrayLiteral("bytes=10-15"));
    QCOMPARE(tamperedResponse.status, 502);
    QVERIFY(!tamperedResponse.body.contains(QByteArrayLiteral("Encrypted TS payload for TSSL")));
}

void EncryptedHlsPlaybackProxyTest::localPackageRestoresSourceNameAndVerifiesSegments()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto identifier = identifierBytes('L');
    const auto sourceFileName = QStringLiteral("Local Private Movie.mkv");
    const auto sourceNameKey = QByteArray(32, '\x45');
    const auto sourceNameIv = QByteArray(16, '\x23');
    const auto sourceNameEncrypted = AesGcmDecryptor::encryptAuthenticatedData(
        sourceFileName.toUtf8(),
        sourceNameKey,
        sourceNameIv,
        TsslPackage::sourceFileNameAuthenticatedData(identifier));
    QVERIFY(sourceNameEncrypted.has_value());

    const QByteArray plainManifest =
        "#EXTM3U\n#EXT-X-VERSION:3\n#EXTINF:4.0,\nsegment.ts\n#EXT-X-ENDLIST\n";
    auto manifest = HlsManifestValidator::insertM3u8sIdentifier(plainManifest, identifier);
    QVERIFY(manifest.has_value());
    manifest = HlsManifestValidator::insertEncryptedSourceFileName(*manifest, *sourceNameEncrypted);
    QVERIFY(manifest.has_value());

    const auto segmentKey = QByteArray::fromHex(
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    const auto segmentIv = QByteArray::fromHex("000102030405060708090a0b0c0d0e0f");
    const auto encryptedSegment = AesGcmDecryptor::encryptTsSegment(
        QByteArrayLiteral("local verified segment"), segmentKey, segmentIv);
    QVERIFY(encryptedSegment.has_value());

    const auto manifestPath = temporary.filePath(QStringLiteral("index.m3u8s"));
    QFile manifestFile(manifestPath);
    QVERIFY(manifestFile.open(QIODevice::WriteOnly));
    QCOMPARE(manifestFile.write(*manifest), manifest->size());
    manifestFile.close();
    const auto segmentPath = temporary.filePath(QStringLiteral("segment.ts"));
    QFile segmentFile(segmentPath);
    QVERIFY(segmentFile.open(QIODevice::WriteOnly));
    QCOMPARE(segmentFile.write(*encryptedSegment), encryptedSegment->size());
    segmentFile.close();

    TsslStore store(temporary.filePath(QStringLiteral("store")));
    const TsslPackage package {
        .version = 3,
        .identifier = identifier,
        .rootManifestDigest = QCryptographicHash::hash(*manifest, QCryptographicHash::Sha256),
        .encryptedSourceFileName = *sourceNameEncrypted,
        .sourceFileNameKey = sourceNameKey,
        .segmentKeys = {
            { QStringLiteral("segment.ts"), segmentKey },
        },
    };
    QVERIFY(store.savePackage(package).has_value());
    EncryptedHlsPlaybackProxy proxy(store);

    std::optional<EncryptedHlsPrepareResult> prepared;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    proxy.prepareLocalStream(manifestPath, [&](EncryptedHlsPrepareResult result) {
        prepared.emplace(std::move(result));
        loop.quit();
    });
    timer.start(5000);
    loop.exec();

    QVERIFY(prepared.has_value());
    if (!prepared->has_value()) {
        QFAIL(qPrintable(prepared->error()));
    }
    QCOMPARE((**prepared).displayName, sourceFileName);
    QCOMPARE(get((**prepared).url).body, *manifest);
    const auto segmentUrl = (**prepared).url.resolved(QUrl(QStringLiteral("segment.ts")));
    const auto response = get(segmentUrl);
    QCOMPARE(response.status, 200);
    QCOMPARE(response.body, QByteArrayLiteral("local verified segment"));

    QVERIFY(segmentFile.open(QIODevice::ReadWrite));
    auto tampered = segmentFile.readAll();
    tampered.back() ^= 0x01;
    segmentFile.resize(0);
    QVERIFY(segmentFile.seek(0));
    QCOMPARE(segmentFile.write(tampered), tampered.size());
    segmentFile.close();
    QCOMPARE(get(segmentUrl).status, 502);
}

void EncryptedHlsPlaybackProxyTest::largeLocalContainerStreamsToSlowClient()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    auto manifest = HlsManifestValidator::insertM3u8sIdentifier(
        QByteArrayLiteral("#EXTM3U\n#EXT-X-VERSION:3\n#EXTINF:4.0,\nsegment.ts\n#EXT-X-ENDLIST\n"),
        identifierBytes('M'));
    QVERIFY(manifest.has_value());
    constexpr qsizetype payloadSize = 32 * 1024 * 1024 + 7;
    const QByteArray sourceNameKey(32, '\x44');
    const auto encryptedSourceName = AesGcmDecryptor::encryptAuthenticatedData(
        QByteArrayLiteral("Memory probe.mkv"), sourceNameKey, QByteArray(16, '\x24'),
        TsslPackage::sourceFileNameAuthenticatedData(identifierBytes('M')));
    QVERIFY(encryptedSourceName.has_value());
    manifest = HlsManifestValidator::insertEncryptedSourceFileName(*manifest, *encryptedSourceName);
    QVERIFY(manifest.has_value());
    QByteArray payload(payloadSize, '\x71');
    const auto digest = QCryptographicHash::hash(payload, QCryptographicHash::Sha256);
    const QByteArray key(32, '\x42');
    auto encrypted = AesGcmDecryptor::encryptTsSegment(payload, key, QByteArray(16, '\x23'));
    QVERIFY(encrypted.has_value());
    QVERIFY(writeFile(temporary.filePath(QStringLiteral("index.m3u8s")), *manifest));
    QVERIFY(writeFile(temporary.filePath(QStringLiteral("segment.ts")), *encrypted));
    QByteArray().swap(payload);
    QByteArray().swap(*encrypted);
    const auto archivePath = temporary.filePath(QStringLiteral("movie.m3u8sp"));
    const auto index = EncryptedHlsTarContainer::build(temporary.path(), archivePath, QStringLiteral("index.m3u8s"));
    QVERIFY(index.has_value());
    TsslStore store(temporary.filePath(QStringLiteral("store")));
    const TsslPackage package {
        .version = 4,
        .containerFormat = QStringLiteral("m3u8sp-tar-index-v1"),
        .containerIndexSha256 = index->sha256,
        .containerLength = index->containerLength,
        .identifier = identifierBytes('M'),
        .rootManifestDigest = QCryptographicHash::hash(*manifest, QCryptographicHash::Sha256),
        .encryptedSourceFileName = *encryptedSourceName,
        .sourceFileNameKey = sourceNameKey,
        .segmentKeys = { { QStringLiteral("segment.ts"), key } },
    };
    QVERIFY(store.savePackage(package).has_value());
    EncryptedHlsPlaybackProxy proxy(store);
    std::optional<EncryptedHlsPrepareResult> prepared;
    proxy.prepareLocalStream(archivePath, [&](EncryptedHlsPrepareResult result) {
        prepared.emplace(std::move(result));
    });
    QTRY_VERIFY(prepared.has_value());
    if (!*prepared) QFAIL(qPrintable(prepared->error()));
    const auto segmentUrl = (**prepared).url.resolved(QUrl(QStringLiteral("segment.ts")));
    const auto requestBytes = "GET " + segmentUrl.path().toUtf8() +
        " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    QTcpSocket client;
    client.setReadBufferSize(64 * 1024);
    client.connectToHost(segmentUrl.host(), segmentUrl.port());
    QTRY_COMPARE(client.state(), QAbstractSocket::ConnectedState);
    client.write(requestBytes);
    QTRY_VERIFY(client.bytesAvailable() > 0);
    // Hold back the consumer so a full-segment socket write would retain a
    // second large allocation. Also used for external memory measurements.
    QTest::qWait(1000);
    auto first = client.readAll();
    const auto headerEnd = first.indexOf("\r\n\r\n");
    QVERIFY(headerEnd >= 0);
    QVERIFY(first.startsWith("HTTP/1.1 200"));
    QVERIFY(first.left(headerEnd).contains("Content-Length: " + QByteArray::number(payloadSize)));
    QCryptographicHash receivedHash(QCryptographicHash::Sha256);
    receivedHash.addData(QByteArrayView(first).sliced(headerEnd + 4));
    qint64 receivedBytes = first.size() - headerEnd - 4;
    QEventLoop loop;
    const auto consume = [&]() {
        const auto chunk = client.readAll();
        receivedHash.addData(chunk);
        receivedBytes += chunk.size();
        if (receivedBytes >= payloadSize) loop.quit();
    };
    connect(&client, &QTcpSocket::readyRead, &loop, consume);
    connect(&client, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    if (receivedBytes < payloadSize) loop.exec();
    consume();
    QCOMPARE(receivedBytes, payloadSize);
    QCOMPARE(receivedHash.result(), digest);
    QCOMPARE(get(segmentUrl, QByteArrayLiteral("bytes=-7")).body, QByteArray(7, '\x71'));
    QCOMPARE(get(segmentUrl, QByteArrayLiteral("bytes=999999999-")).status, 416);
    const auto headResponse = get(segmentUrl, {}, true);
    QCOMPARE(headResponse.status, 200);
    QVERIFY(headResponse.body.isEmpty());

    QTcpSocket cancelled;
    cancelled.setReadBufferSize(64 * 1024);
    cancelled.connectToHost(segmentUrl.host(), segmentUrl.port());
    QTRY_COMPARE(cancelled.state(), QAbstractSocket::ConnectedState);
    cancelled.write(requestBytes);
    QTRY_VERIFY(cancelled.bytesAvailable() > 0);
    proxy.revoke((**prepared).sessionId);
    // Drain the small amount already delivered so the client can observe FIN.
    QElapsedTimer closeDeadline;
    closeDeadline.start();
    while (cancelled.state() != QAbstractSocket::UnconnectedState && closeDeadline.elapsed() < 10000) {
        cancelled.readAll();
        QTest::qWait(10);
    }
    QCOMPARE(cancelled.state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(get(segmentUrl).status, 404);
}

void EncryptedHlsPlaybackProxyTest::localEncryptedPlaybackLimitsReadAheadAndRestoresNetworkDefaults()
{
    const auto ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty()) QSKIP("FFmpeg is required to generate the playback fixture");
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    QProcess encoder;
    encoder.setWorkingDirectory(temporary.path());
    encoder.start(ffmpeg, {
        "-hide_banner", "-loglevel", "error", "-y",
        "-f", "lavfi", "-i", "testsrc2=size=160x90:rate=10",
        "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000",
        "-f", "lavfi", "-i", "sine=frequency=880:sample_rate=48000",
        "-map", "0:v", "-map", "1:a", "-map", "2:a", "-t", "30",
        "-c:v", "mpeg2video", "-g", "20", "-c:a", "mp2",
        "-f", "hls", "-hls_time", "2", "-hls_list_size", "0", "plain.m3u8",
    });
    QVERIFY(encoder.waitForFinished(30000));
    QCOMPARE(encoder.exitCode(), 0);
    {
        PlayerController localPlayer;
        QSignalSpy localErrors(&localPlayer, &PlayerController::errorOccurred);
        QVERIFY(localPlayer.initializeHeadless());
        localPlayer.playUrl(QUrl::fromLocalFile(temporary.filePath(QStringLiteral("plain.m3u8"))).toString());
        QTRY_VERIFY_WITH_TIMEOUT(localPlayer.position() > 0.1, 10000);
        QVERIFY(localErrors.isEmpty());
        // Resume also uses per-file options without the encrypted cache profile.
        localPlayer.playUrl(QUrl::fromLocalFile(temporary.filePath(QStringLiteral("plain.m3u8"))).toString(), 12.0);
        QTRY_VERIFY_WITH_TIMEOUT(localPlayer.position() >= 12.0, 10000);
        QVERIFY(localErrors.isEmpty());
        localPlayer.shutdown();
    }
    QFile plainManifest(temporary.filePath(QStringLiteral("plain.m3u8")));
    QVERIFY(plainManifest.open(QIODevice::ReadOnly));
    const auto identifier = identifierBytes('P');
    auto manifest = HlsManifestValidator::insertM3u8sIdentifier(plainManifest.readAll(), identifier);
    QVERIFY(manifest.has_value());
    const QByteArray nameKey(32, '\x44');
    const auto name = AesGcmDecryptor::encryptAuthenticatedData(
        QByteArrayLiteral("Playback probe.mkv"), nameKey, QByteArray(16, '\x24'),
        TsslPackage::sourceFileNameAuthenticatedData(identifier));
    QVERIFY(name.has_value());
    manifest = HlsManifestValidator::insertEncryptedSourceFileName(*manifest, *name);
    QVERIFY(manifest.has_value());
    QVERIFY(writeFile(temporary.filePath(QStringLiteral("index.m3u8s")), *manifest));
    QHash<QString, QByteArray> keys;
    for (const auto& segmentName : QDir(temporary.path()).entryList({ "*.ts" }, QDir::Files)) {
        QFile segment(temporary.filePath(segmentName));
        QVERIFY(segment.open(QIODevice::ReadOnly));
        auto encrypted = AesGcmDecryptor::encryptTsSegment(segment.readAll());
        QVERIFY(encrypted.has_value());
        segment.close();
        QVERIFY(writeFile(segment.fileName(), encrypted->bytes));
        keys.insert(segmentName, std::move(encrypted->key));
    }
    const auto archivePath = temporary.filePath(QStringLiteral("movie.m3u8sp"));
    const auto index = EncryptedHlsTarContainer::build(temporary.path(), archivePath, QStringLiteral("index.m3u8s"));
    QVERIFY(index.has_value());
    TsslStore store(temporary.filePath(QStringLiteral("store")));
    const TsslPackage package {
        .version = 4,
        .containerFormat = QStringLiteral("m3u8sp-tar-index-v1"),
        .containerIndexSha256 = index->sha256,
        .containerLength = index->containerLength,
        .identifier = identifier,
        .rootManifestDigest = QCryptographicHash::hash(*manifest, QCryptographicHash::Sha256),
        .encryptedSourceFileName = *name,
        .sourceFileNameKey = nameKey,
        .segmentKeys = std::move(keys),
    };
    QVERIFY(store.savePackage(package).has_value());
    EncryptedHlsPlaybackProxy proxy(store);
    std::optional<EncryptedHlsPrepareResult> prepared;
    proxy.prepareLocalStream(archivePath, [&](EncryptedHlsPrepareResult result) {
        prepared.emplace(std::move(result));
    });
    QTRY_VERIFY(prepared.has_value());
    if (!*prepared) QFAIL(qPrintable(prepared->error()));
    PlayerController player;
    QSignalSpy errors(&player, &PlayerController::errorOccurred);
    QVERIFY(player.initializeHeadless());
    const auto url = (**prepared).url.toString();
    player.playUrl(url, 0.0, {}, {}, false, -1, true);
    QTRY_VERIFY_WITH_TIMEOUT(player.position() > 0.1, 10000);
    player.pause();
    QTRY_VERIFY(player.cacheDurationSeconds() > 2.0);
    QTest::qWait(300);
    QVERIFY(player.cacheDurationSeconds() < 11.0);
    QCOMPARE(player.audioTracks()->count(), 2);
    player.selectAudioTrack(1);
    QTRY_VERIFY(player.audioTracks()->trackAt(1)->selected);
    const auto subtitlePath = temporary.filePath(QStringLiteral("test.srt"));
    QVERIFY(writeFile(subtitlePath, QByteArrayLiteral("1\n00:00:00,000 --> 00:00:29,000\nMemory test\n")));
    player.loadExternalSubtitle(subtitlePath);
    QTRY_COMPARE(player.subtitleTracks()->count(), 1);
    player.selectSubtitleTrack(0);
    QTRY_VERIFY(player.subtitleTracks()->trackAt(0)->selected);
    player.seekAbsolute(15.0);
    QTRY_VERIFY_WITH_TIMEOUT(player.position() >= 14.0, 10000);

    // Replacing with a WebDAV Range stream must restore the network defaults.
    FakeWebDavServer origin;
    QVERIFY(origin.listen());
    QFile archive(archivePath);
    QVERIFY(archive.open(QIODevice::ReadOnly));
    origin.container = archive.readAll();
    ServerConfig server;
    server.serviceType = ServiceType::WebDAV;
    server.baseUrl = origin.containerUrl().adjusted(QUrl::RemoveFilename).toString();
    std::optional<EncryptedHlsPrepareResult> remotePrepared;
    proxy.prepareStream(server, {}, origin.containerUrl(), [&](EncryptedHlsPrepareResult result) {
        remotePrepared.emplace(std::move(result));
    });
    QTRY_VERIFY(remotePrepared.has_value());
    if (!*remotePrepared) QFAIL(qPrintable(remotePrepared->error()));
    player.playUrl((**remotePrepared).url.toString());
    QTRY_VERIFY_WITH_TIMEOUT(player.position() > 0.1 && player.position() < 5.0, 10000);
    player.pause();
    QTRY_VERIFY_WITH_TIMEOUT(player.cacheDurationSeconds() > 12.0, 10000);
    QVERIFY(errors.isEmpty());
    player.stop();
    player.shutdown();
    proxy.revoke((**prepared).sessionId);
    proxy.revoke((**remotePrepared).sessionId);
}

void EncryptedHlsPlaybackProxyTest::mismatchedIdentifierIsRejectedBeforePlayback()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    FakeWebDavServer origin;
    QVERIFY(origin.listen());

    const TsslPackage package {
        .identifier = identifierBytes('B'),
        .rootManifestDigest = QCryptographicHash::hash(origin.manifest, QCryptographicHash::Sha256),
        .segmentKeys = {
            { QStringLiteral("segment.ts"), QByteArray(32, '\x11') },
        },
    };
    TsslStore store(temporary.filePath(QStringLiteral("store")));
    QVERIFY(store.savePackage(package).has_value());
    EncryptedHlsPlaybackProxy proxy(store);
    ServerConfig server;
    server.id = QStringLiteral("test-webdav");
    server.name = QStringLiteral("Test WebDAV");
    server.baseUrl = origin.manifestUrl().adjusted(QUrl::RemoveFilename).toString();
    server.serviceType = ServiceType::WebDAV;

    std::optional<EncryptedHlsPrepareResult> prepared;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    proxy.prepareStream(server, {}, origin.manifestUrl(), [&](EncryptedHlsPrepareResult result) {
        prepared.emplace(std::move(result));
        loop.quit();
    });
    timer.start(5000);
    loop.exec();

    QVERIFY(prepared.has_value());
    QVERIFY(!prepared->has_value());
    QVERIFY(prepared->error().contains(QStringLiteral("identifier"), Qt::CaseInsensitive));
}

void EncryptedHlsPlaybackProxyTest::containerPreviewSurvivesOversizedManifestWithUtf8Head()
{
    // Regression: real .m3u8sp manifests exceed the 16 KiB listing window
    // (segment URI lines) and the window edge cuts multi-byte UTF-8 names in
    // the segment list. Both used to abort the container preview with an
    // error dialog when entering a WebDAV folder.
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    QByteArray manifest = QByteArrayLiteral("#EXTM3U\n#M3U8S-IDENTIFIER:") + identifierBytes()
        + QByteArrayLiteral("\n#EXT-X-VERSION:3\n");
    // Segment lines are 12 bytes: 第(3) 0(1) 1(1) 话(3) . t s \n. Fill the
    // manifest up to the probe window, then pad the final line so the 16 KiB
    // boundary keeps only the first byte of a 话 sequence, reproducing the
    // real-world mid-character window cut.
    const QByteArray cjkLine = QString::fromUtf8("\u7b2c01\u8a71.ts\n").toUtf8();
    QCOMPARE(cjkLine.size(), 12);
    while (manifest.size() + cjkLine.size() < 16 * 1024) {
        manifest += cjkLine;
    }
    // Start one final line so that its 话 sequence straddles the 16 KiB edge:
    // the character occupies bytes [start+5, start+8), so start+5 <= 16383
    // < start+8 leaves the window holding only its first two bytes.
    while (manifest.size() < 16 * 1024 - 6) {
        manifest += 'A';
    }
    manifest += cjkLine;
    QVERIFY(manifest.size() >= 16 * 1024);
    manifest += QByteArrayLiteral("#EXT-X-ENDLIST\n");
    // The fixed probe window must land mid-line (inside a multi-byte CJK
    // sequence here): exactly the boundary the container preview used to
    // choke on once the manifest outgrew the window.
    QVERIFY(!manifest.first(16 * 1024).endsWith('\n'));
    QVERIFY(writeFile(temporary.filePath(QStringLiteral("index.m3u8s")), manifest));
    QVERIFY(QDir().mkpath(temporary.filePath(QStringLiteral("segments"))));
    QVERIFY(writeFile(temporary.filePath(QStringLiteral("segments/000001.ts")),
                      QByteArrayLiteral("encrypted-segment-bytes")));

    const auto archivePath = temporary.filePath(QStringLiteral("movie.m3u8sp"));
    const auto built = EncryptedHlsTarContainer::build(temporary.path(), archivePath,
                                                       QStringLiteral("index.m3u8s"));
    if (!built) QFAIL(qPrintable(built.error()));

    QFile archive(archivePath);
    QVERIFY(archive.open(QIODevice::ReadOnly));

    FakeWebDavServer origin;
    QVERIFY(origin.listen());
    origin.container = archive.readAll();

    TsslStore store(temporary.filePath(QStringLiteral("store")));
    EncryptedHlsPlaybackProxy proxy(store);
    ServerConfig server;
    server.id = QStringLiteral("container-preview-webdav");
    server.name = QStringLiteral("Container Preview WebDAV");
    server.baseUrl = origin.containerUrl().adjusted(QUrl::RemoveFilename).toString();
    server.serviceType = ServiceType::WebDAV;

    std::optional<EncryptedHlsIdentifierPreviewResult> resolved;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    proxy.resolveIdentifierPreview(server, {}, origin.containerUrl(), QStringLiteral("100|now"),
                                   [&](EncryptedHlsIdentifierPreviewResult result) {
        resolved.emplace(std::move(result));
        loop.quit();
    });
    timer.start(5000);
    loop.exec();

    QVERIFY(resolved.has_value());
    if (!resolved->has_value()) {
        QFAIL(qPrintable(resolved->error()));
    }
    QCOMPARE((**resolved).identifier, QStringLiteral("AAAAAAAAAAAAAAAA...AAAAAAAAAAAA"));
}

void EncryptedHlsPlaybackProxyTest::containerPreviewReportsErrorWithoutRangeSupport()
{
    // Regression: a server that rejects ranged reads used to drive the
    // container probe's error path, which invoked a moved-from callback and
    // crashed the process (std::bad_function_call -> abort dialog).
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    const QByteArray manifest = QByteArrayLiteral("#EXTM3U\n#M3U8S-IDENTIFIER:") + identifierBytes()
        + QByteArrayLiteral("\n#EXT-X-VERSION:3\n000001.ts\n#EXT-X-ENDLIST\n");
    QVERIFY(writeFile(temporary.filePath(QStringLiteral("index.m3u8s")), manifest));
    QVERIFY(QDir().mkpath(temporary.filePath(QStringLiteral("segments"))));
    QVERIFY(writeFile(temporary.filePath(QStringLiteral("segments/000001.ts")),
                      QByteArrayLiteral("encrypted-segment-bytes")));
    const auto archivePath = temporary.filePath(QStringLiteral("movie.m3u8sp"));
    const auto built = EncryptedHlsTarContainer::build(temporary.path(), archivePath,
                                                       QStringLiteral("index.m3u8s"));
    if (!built) QFAIL(qPrintable(built.error()));
    QFile archive(archivePath);
    QVERIFY(archive.open(QIODevice::ReadOnly));

    FakeWebDavServer origin;
    QVERIFY(origin.listen());
    origin.container = archive.readAll();
    origin.supportsRange = false;

    TsslStore store(temporary.filePath(QStringLiteral("store")));
    EncryptedHlsPlaybackProxy proxy(store);
    ServerConfig server;
    server.id = QStringLiteral("norange-preview-webdav");
    server.name = QStringLiteral("No-Range Preview WebDAV");
    server.baseUrl = origin.containerUrl().adjusted(QUrl::RemoveFilename).toString();
    server.serviceType = ServiceType::WebDAV;

    std::optional<EncryptedHlsIdentifierPreviewResult> resolved;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    proxy.resolveIdentifierPreview(server, {}, origin.containerUrl(), QStringLiteral("7|now"),
                                   [&](EncryptedHlsIdentifierPreviewResult result) {
        resolved.emplace(std::move(result));
        loop.quit();
    });
    timer.start(5000);
    loop.exec();

    QVERIFY(resolved.has_value());
    QVERIFY(!resolved->has_value());
    QVERIFY(resolved->error().contains(QStringLiteral("range"), Qt::CaseInsensitive));
}

void EncryptedHlsPlaybackProxyTest::previewRetriesTransientFailuresAndCachesNothingOnFailure()
{
    // Regression: sporadic server throttling used to blank a row for 30 s
    // (failure negative-cache, no retry), which users saw as metadata that
    // "randomly doesn't show" while the file still played fine.
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    FakeWebDavServer origin;
    QVERIFY(origin.listen());
    origin.failFirstRequests = 3; // probe + fallback read + first retry probe

    TsslStore store(temporary.filePath(QStringLiteral("store")));
    EncryptedHlsPlaybackProxy proxy(store);
    ServerConfig server;
    server.id = QStringLiteral("flaky-preview-webdav");
    server.name = QStringLiteral("Flaky Preview WebDAV");
    server.baseUrl = origin.manifestUrl().adjusted(QUrl::RemoveFilename).toString();
    server.serviceType = ServiceType::WebDAV;

    std::optional<EncryptedHlsIdentifierPreviewResult> resolved;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    proxy.resolveIdentifierPreview(server, {}, origin.manifestUrl(), QStringLiteral("9|now"),
                                   [&](EncryptedHlsIdentifierPreviewResult result) {
        resolved.emplace(std::move(result));
        loop.quit();
    });
    timer.start(8000);
    loop.exec();

    QVERIFY(resolved.has_value());
    if (!resolved->has_value()) {
        QFAIL(qPrintable(resolved->error()));
    }
    QCOMPARE((**resolved).identifier, QStringLiteral("AAAAAAAAAAAAAAAA...AAAAAAAAAAAA"));

    // The recovered success is cached: a repeat listing read costs no request.
    const auto requestsAfterFirst = origin.requestCount;
    std::optional<EncryptedHlsIdentifierPreviewResult> cached;
    QEventLoop cachedLoop;
    QTimer cachedTimer;
    cachedTimer.setSingleShot(true);
    connect(&cachedTimer, &QTimer::timeout, &cachedLoop, &QEventLoop::quit);
    proxy.resolveIdentifierPreview(server, {}, origin.manifestUrl(), QStringLiteral("9|now"),
                                   [&](EncryptedHlsIdentifierPreviewResult result) {
        cached.emplace(std::move(result));
        cachedLoop.quit();
    });
    cachedTimer.start(1000);
    cachedLoop.exec();
    QVERIFY(cached.has_value());
    QVERIFY(cached->has_value());
    QCOMPARE(origin.requestCount, requestsAfterFirst);
}

QTEST_GUILESS_MAIN(EncryptedHlsPlaybackProxyTest)

#include "EncryptedHlsPlaybackProxyTest.moc"
