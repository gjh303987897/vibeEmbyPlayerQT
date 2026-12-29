#include "viewmodels/AppViewModel.h"
#include "viewmodels/HistoryInsights.h"

#include "services/emby/EmbyRecommendationCache.h"
#include "services/credentials/CredentialStore.h"
#include "services/encryptedhls/EncryptedHlsSourcePlanner.h"
#include "services/management/ServiceOperations.h"
#include "services/management/WorkflowSettings.h"
#include "services/webdav/WebDavUploadPlanner.h"
#include "services/backup/TsslImportWorkflow.h"
#include "services/backup/TsslBackupArchive.h"
#include "services/iptv/IptvParser.h"
#include "services/iptv/IptvStreamSelector.h"
#include "services/iptv/IptvStreamWorkflow.h"
#include "services/link/LinkPlaybackService.h"
#include "services/scheduler/ScheduledPlaybackSchedule.h"
#include "utils/AppLogger.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QClipboard>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QStandardPaths>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>
#include <QtMath>
#include <QStringList>
#include <QStyleHints>
#include <QTime>
#include <QUrl>
#include <QUuid>
#include <QtConcurrentRun>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iterator>
#include <memory>
#include <utility>

namespace {
const QString& bundledInterfaceFontFamily()
{
    static const auto family = [] {
        const auto regularFont = QFontDatabase::addApplicationFont(QStringLiteral(":/app/fonts/Inter-Regular.ttf"));
        if (regularFont < 0) {
            AppLogger::warning(QStringLiteral("appearance"), QStringLiteral("Failed to register bundled Inter font"));
            return QString{};
        }
        const std::array additionalFaces{
            QStringLiteral(":/app/fonts/Inter-Light.ttf"),
            QStringLiteral(":/app/fonts/Inter-SemiBold.ttf"),
            QStringLiteral(":/app/fonts/Inter-Bold.ttf")
        };
        for (const auto& face : additionalFaces) {
            if (QFontDatabase::addApplicationFont(face) < 0) {
                AppLogger::warning(QStringLiteral("appearance"), QStringLiteral("Failed to register font %1").arg(face));
            }
        }
        return QFontDatabase::applicationFontFamilies(regularFont).value(0);
    }();
    return family;
}

QString restoreText(const QString& key, bool chinese)
{
    static const QHash<QString, QPair<QString, QString>> texts {
        { QStringLiteral("restore.cardWorking"), { QStringLiteral("Restoring %1%"), QStringLiteral("还原中 %1%") } },
        { QStringLiteral("restore.error.missingKey"), { QStringLiteral("No matching local TSSL key. Import the key for this package and retry."), QStringLiteral("未找到匹配的本地 TSSL 密钥。请导入该加密包的密钥后重试。") } },
        { QStringLiteral("restore.error.container"), { QStringLiteral("The original container is unsupported. Choose MKV or MP4 and retry."), QStringLiteral("原有容器格式暂不支持。请选择 MKV 或 MP4 后重试。") } },
        { QStringLiteral("restore.error.diskFull"), { QStringLiteral("The output disk is full. Free up space and retry."), QStringLiteral("输出磁盘空间不足，请释放空间后重试。") } },
        { QStringLiteral("restore.error.ffmpeg"), { QStringLiteral("FFmpeg could not start. Choose an available FFmpeg executable."), QStringLiteral("无法启动 FFmpeg，请选择可用的 FFmpeg 程序。") } },
        { QStringLiteral("restore.error.restore"), { QStringLiteral("Restoration failed. Check the package; try MKV if its codecs are incompatible with the output format."), QStringLiteral("还原失败，请检查加密包是否完整；若编码与输出格式不兼容，请尝试 MKV。") } },
        { QStringLiteral("restore.error.output"), { QStringLiteral("Choose an existing writable output folder."), QStringLiteral("请选择存在且可写入的输出文件夹。") } },
        { QStringLiteral("restore.error.timeout"), { QStringLiteral("FFmpeg stopped responding. The partial output has been removed."), QStringLiteral("FFmpeg 长时间无响应，未完成的输出已清理。") } },
        { QStringLiteral("restore.error.integrity"), { QStringLiteral("A package resource is missing or failed authentication. Check the package before retrying."), QStringLiteral("加密包资源缺失或未通过完整性验证，请检查加密包后重试。") } },
        { QStringLiteral("restore.error.save"), { QStringLiteral("Unable to save the restored video. Check permissions, available space and destination files."), QStringLiteral("无法保存还原的视频，请检查目录权限、磁盘空间和目标文件。") } },
        { QStringLiteral("restore.title"), { QStringLiteral("Video Restore"), QStringLiteral("视频还原") } },
        { QStringLiteral("restore.subtitle"), { QStringLiteral("Restore M3U8S / M3U8SP packages to ordinary video files"), QStringLiteral("将 M3U8S / M3U8SP 加密包还原为普通视频文件") } },
        { QStringLiteral("restore.cardSubtitle"), { QStringLiteral("Decrypt packages · Restore video files"), QStringLiteral("解密加密包 · 还原视频文件") } },
        { QStringLiteral("restore.heroTitle"), { QStringLiteral("Bring your videos back"), QStringLiteral("还原你的加密视频") } },
        { QStringLiteral("restore.heroSubtitle"), { QStringLiteral("Recover the stored filename and container, with no additional encoding."), QStringLiteral("恢复已保存的原文件名与容器格式，不再额外转码。") } },
        { QStringLiteral("restore.addFiles"), { QStringLiteral("Add encrypted files"), QStringLiteral("添加加密文件") } },
        { QStringLiteral("restore.output"), { QStringLiteral("Output folder"), QStringLiteral("输出文件夹") } },
        { QStringLiteral("restore.chooseOutput"), { QStringLiteral("Choose folder"), QStringLiteral("选择文件夹") } },
        { QStringLiteral("restore.chooseOutputHint"), { QStringLiteral("Choose where to save restored videos"), QStringLiteral("选择还原视频的保存位置") } },
        { QStringLiteral("restore.format"), { QStringLiteral("Output format"), QStringLiteral("输出格式") } },
        { QStringLiteral("restore.original"), { QStringLiteral("Original format"), QStringLiteral("原有格式") } },
        { QStringLiteral("restore.formatHint"), { QStringLiteral("Original format uses the stored filename. Legacy packages without a filename are saved as MKV."), QStringLiteral("原有格式使用包内保存的文件名；未保存原文件名的旧版包将输出为 MKV。") } },
        { QStringLiteral("restore.note"), { QStringLiteral("Only video, audio and subtitles retained in the package can be recovered. Lossy encoding performed during packaging cannot be reversed."), QStringLiteral("仅能恢复加密包中保留的视频、音轨和字幕。制作加密包时发生的有损转码无法逆转。") } },
        { QStringLiteral("restore.keysHint"), { QStringLiteral("A matching local TSSL key is required. Import a saved key if this package was created on another device."), QStringLiteral("需要匹配的本地 TSSL 密钥；在其他设备制作的加密包请先导入已保存的密钥。") } },
        { QStringLiteral("restore.start"), { QStringLiteral("Start restoring"), QStringLiteral("开始还原") } },
        { QStringLiteral("restore.cancel"), { QStringLiteral("Cancel batch"), QStringLiteral("取消还原") } },
        { QStringLiteral("restore.clear"), { QStringLiteral("Clear list"), QStringLiteral("清空列表") } },
        { QStringLiteral("restore.queue"), { QStringLiteral("Restoration queue"), QStringLiteral("还原队列") } },
        { QStringLiteral("restore.queueCount"), { QStringLiteral("%1 files"), QStringLiteral("%1 个文件") } },
        { QStringLiteral("restore.emptyTitle"), { QStringLiteral("Choose your encrypted videos"), QStringLiteral("添加需要还原的加密视频") } },
        { QStringLiteral("restore.emptyHint"), { QStringLiteral("Select .m3u8sp files or .m3u8s manifests. Keep the M3U8S segment folder intact."), QStringLiteral("选择 .m3u8sp 文件或 .m3u8s 清单文件。M3U8S 文件需保留完整的分片目录。") } },
        { QStringLiteral("restore.summary"), { QStringLiteral("%1 restored · %2 failed"), QStringLiteral("已还原 %1 个 · 失败 %2 个") } },
        { QStringLiteral("restore.safeOutput"), { QStringLiteral("Existing files receive a numbered name. Source packages and TSSL keys are kept."), QStringLiteral("同名文件自动编号保存，原加密包和 TSSL 密钥会保留。") } },
        { QStringLiteral("restore.legacy"), { QStringLiteral("Legacy package: original filename unavailable; MKV used by default"), QStringLiteral("旧版包未保存原文件名，默认使用 MKV") } },
        { QStringLiteral("restore.invalidSource"), { QStringLiteral("Choose readable M3U8S or M3U8SP files."), QStringLiteral("请选择可读取的 M3U8S 或 M3U8SP 文件。") } },
        { QStringLiteral("restore.phase.idle"), { QStringLiteral("Ready to restore"), QStringLiteral("等待还原") } },
        { QStringLiteral("restore.phase.queued"), { QStringLiteral("Queued"), QStringLiteral("待处理") } },
        { QStringLiteral("restore.phase.preparing"), { QStringLiteral("Validating package and key"), QStringLiteral("校验加密包与密钥") } },
        { QStringLiteral("restore.phase.restoring"), { QStringLiteral("Decrypting and restoring"), QStringLiteral("正在解密并还原") } },
        { QStringLiteral("restore.phase.canceling"), { QStringLiteral("Canceling…"), QStringLiteral("正在取消…") } },
        { QStringLiteral("restore.phase.canceled"), { QStringLiteral("Canceled"), QStringLiteral("已取消") } },
        { QStringLiteral("restore.phase.completed"), { QStringLiteral("Restored"), QStringLiteral("已还原") } },
        { QStringLiteral("restore.phase.failed"), { QStringLiteral("Failed"), QStringLiteral("失败") } },
    };
    const auto it = texts.constFind(key);
    return it == texts.cend() ? key : chinese ? it->second : it->first;
}

constexpr qint64 usageNetworkFlushBytes = 1024 * 1024;
constexpr qint64 usageWatchFlushSeconds = 15;
constexpr int usageFlushIntervalMs = 15000;
constexpr qint64 playbackTicksPerSecond = 10'000'000;
constexpr int recentPlaybackProgressMergeMs = 30000;
constexpr int continueRefreshAfterStopMs = 1500;
// Give Qt Quick one frame to present the card's loading state before starting
// the activation preparation.  The previous 60 ms delay made clicks feel
// unresponsive, especially when the activation itself was fast (for example a
// cached Emby session).
constexpr int serviceActivationFeedbackMs = 16;
// Leave one render interval between the final geometry frame and model/page
// construction.  This keeps the full-page card visible before the GUI does
// the intentionally heavier activation commit.
constexpr int serviceActivationCommitDelayMs = 16;
// The destination loader gets one frame before the home requests start.  A
// longer fixed pause directly increases every Emby/Jellyfin opening time.
constexpr int homeDataStartDelayMs = 16;
// Cache-first home: re-entering the home view within this window renders the
// models that are already in memory immediately and revalidates them quietly
// in the background instead of replaying the loading panel.
constexpr int homeCacheFreshMs = 120000;
// Quiet revalidation delay after a cached home entry: one card/page transition
// so the network fan-out cannot rebuild delegates mid-animation.
constexpr int homeCacheWarmDelayMs = 650;
// M3U8S and global-history pages contain comparatively large delegate trees.
// Let the card-to-page geometry and opacity transition finish before applying
// their first model refresh, otherwise a fast local read can rebuild dozens of
// delegates in the middle of the opening animation.
constexpr int builtInServiceRefreshDelayMs = 560;
// The QML card transition expands for 390 ms.  The fallback only covers
// cases where the QML completion callback cannot be delivered (for example
// when transitions are disabled while a click is in flight); normal clicks
// release the gate from QML at the exact end of the geometry animation.
constexpr int serviceTransitionFallbackMs = 1200;
constexpr int embyRecommendationFetchLimit = 32;
constexpr qsizetype embyRecommendationVisibleLimit = 8;

struct ServiceActivationData final {
    std::optional<UserSession> session;
    QString sessionReference;
    std::optional<QString> storedPassword;
    std::optional<IptvPlaylist> iptvPlaylist;
    std::vector<IptvChannel> iptvChannels;
    QString warning;
};

using ServiceActivationResult = std::expected<ServiceActivationData, QString>;

using TsslRestoreSummary = TsslImportSummary;

struct GlobalHistoryPageData final {
    std::vector<PlaybackHistoryItem> items;
    int loadedCount {};
    QVariantMap summary;
};

using HistoryInsights::historyWeekBars;
using HistoryWeek = HistoryInsights::Week;

QVariantMap summarizePlaybackHistory(const std::vector<PlaybackHistoryDay>& days, int retentionDays)
{
    const auto today = QDate::currentDate();
    HistoryWeek recent {};
    int total = 0;
    int completed = 0;
    int inProgress = 0;
    for (const auto& day : days) {
        total += day.records;
        completed += day.completed;
        inProgress += day.inProgress;
        const auto age = day.date.daysTo(today);
        if (age >= 0 && age < std::ssize(recent)) {
            recent[static_cast<size_t>(age)] = day.records;
        }
    }

    return {
        {QStringLiteral("total"), total},
        {QStringLiteral("completed"), completed},
        {QStringLiteral("inProgress"), inProgress},
        {QStringLiteral("activeDays"), static_cast<int>(days.size())},
        {QStringLiteral("today"), today.toString(Qt::ISODate)},
        {QStringLiteral("yesterday"), today.addDays(-1).toString(Qt::ISODate)},
        {QStringLiteral("week"), historyWeekBars(recent, today, retentionDays)},
    };
}

using GlobalHistoryPageResult = std::expected<GlobalHistoryPageData, QString>;

QString serviceActivationConnectionName()
{
    return QStringLiteral("vibeplayer_service_activation_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
}

ServiceActivationResult prepareServiceActivation(const ServiceCard& card, const QString& databasePath,
                                                const ServiceCredentialCache::Credential& cached)
{
    ServiceActivationData data;
    switch (card.server.serviceType) {
    case ServiceType::IPTV: {
        SessionRepository repository(serviceActivationConnectionName(), databasePath);
        auto playlist = repository.loadIptvPlaylist(card.server.id);
        if (!playlist) {
            return std::unexpected(playlist.error());
        }
        if (!playlist->has_value()) {
            return std::unexpected(QStringLiteral("IPTV playlist data was not found"));
        }
        auto channels = repository.loadIptvChannels(card.server.id);
        if (!channels) {
            return std::unexpected(channels.error());
        }
        data.iptvPlaylist = std::move(**playlist);
        data.iptvChannels = std::move(*channels);
        break;
    }
    case ServiceType::Navidrome:
    case ServiceType::WebDAV:
        if (card.server.autoLogin && CredentialStore::isAvailable()) {
            if (!cached.value.isEmpty()) {
                data.storedPassword = cached.value;
                break;
            }
            auto password = CredentialStore::loadPassword(card.server.id);
            if (!password) {
                data.warning = password.error();
            } else if (password->has_value()) {
                data.storedPassword = std::move(**password);
            }
        }
        break;
    case ServiceType::Emby:
    case ServiceType::Jellyfin:
        if (card.server.autoLogin) {
            SessionRepository repository(serviceActivationConnectionName(), databasePath);
            SessionRepository::TokenHint hint{cached.reference, cached.value};
            auto session = repository.loadSession(card.server.id, &hint);
            if (!session) {
                return std::unexpected(session.error());
            }
            if (session->has_value()) {
                data.session = std::move(**session);
                data.sessionReference = std::move(hint.reference);
            }
        }
        break;
    default:
        break;
    }
    return data;
}

ServerConfig linkPlaybackUsageServer()
{
    return ServerConfig {
        .id = QStringLiteral("builtin-link-playback"),
        .name = QStringLiteral("Link Playback"),
        .serviceType = ServiceType::Link,
    };
}

double playbackPercentageForTicks(const MediaItem& item, qint64 positionTicks)
{
    if (item.runTimeTicks > 0) {
        return std::clamp(static_cast<double>(std::max<qint64>(0, positionTicks)) * 100.0 / static_cast<double>(item.runTimeTicks), 0.0, 100.0);
    }
    return std::clamp(item.playedPercentage, 0.0, 100.0);
}

bool credentialsRejected(const NetworkError& error)
{
    return error.httpStatus == 401 || error.httpStatus == 403;
}

QString displayNetworkError(const NetworkError& error)
{
    if (!error.message.isEmpty()) {
        return error.message;
    }
    switch (error.kind) {
    case NetworkErrorKind::InvalidUrl:
        return QStringLiteral("Invalid server URL");
    case NetworkErrorKind::Timeout:
        return QStringLiteral("Network request timed out");
    case NetworkErrorKind::Ssl:
        return QStringLiteral("TLS certificate error");
    case NetworkErrorKind::Http:
        return QStringLiteral("Server returned HTTP %1").arg(error.httpStatus);
    case NetworkErrorKind::Parse:
        return QStringLiteral("Unable to parse server response");
    case NetworkErrorKind::CertificateRejected:
        return QStringLiteral("Certificate rejected");
    case NetworkErrorKind::Transport:
        return QStringLiteral("Network request failed");
    }
    return QStringLiteral("Network request failed");
}

QString linkPlaybackErrorKey(LinkPlaybackError error)
{
    switch (error) {
    case LinkPlaybackError::Empty:
        return QStringLiteral("link.errorEmpty");
    case LinkPlaybackError::TooLong:
        return QStringLiteral("link.errorTooLong");
    case LinkPlaybackError::Invalid:
        return QStringLiteral("link.errorInvalid");
    case LinkPlaybackError::UnsupportedScheme:
        return QStringLiteral("link.errorScheme");
    case LinkPlaybackError::MissingHost:
        return QStringLiteral("link.errorHost");
    case LinkPlaybackError::EmbeddedCredentials:
        return QStringLiteral("link.errorCredentials");
    }
    return QStringLiteral("link.errorInvalid");
}

QString serverIdFor(const QString& baseUrl, ServiceType type)
{
    const auto source = serviceTypeToString(type).toUtf8() + ':' + baseUrl.trimmed().toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex());
}

QString cardIdFor(const QString& baseUrl, ServiceType type, const QString& username)
{
    return ServiceOperations::cardId(baseUrl, type, username);
}

QString iptvServiceIdFor(const QString& sourcePath)
{
    return ServiceOperations::iptvId(sourcePath);
}

QString localMediaRootIdFor(const QString& path)
{
    auto normalized = QDir::fromNativeSeparators(QDir::cleanPath(path));
#ifdef Q_OS_WIN
    normalized = normalized.toCaseFolded();
#endif
    return QString::fromLatin1(QCryptographicHash::hash(normalized.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString defaultIptvGroup()
{
    return QStringLiteral("Default");
}

QString allIptvGroup()
{
    return QStringLiteral("All");
}

QUrl ensureDirectoryUrl(QUrl url)
{
    auto path = url.path();
    if (!path.endsWith(QLatin1Char('/'))) {
        path.append(QLatin1Char('/'));
        url.setPath(path);
    }
    return url;
}

bool isVideoFileName(const QString& name)
{
    const auto suffix = name.section(QLatin1Char('.'), -1).toLower();
    static const QSet<QString> extensions {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"), QStringLiteral("mov"),
        QStringLiteral("webm"), QStringLiteral("ts"), QStringLiteral("m2ts"), QStringLiteral("flv"),
        QStringLiteral("wmv"), QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("m4v"),
        QStringLiteral("3gp"), QStringLiteral("ogv")
    };
    return extensions.contains(suffix);
}

QString sizeText(qint64 bytes)
{
    if (bytes < 0) {
        return QStringLiteral("Unknown size");
    }
    double value = static_cast<double>(bytes);
    QStringList units { QStringLiteral("B"), QStringLiteral("KB"), QStringLiteral("MB"), QStringLiteral("GB"), QStringLiteral("TB") };
    int unit = 0;
    while (value >= 1024.0 && unit < units.size() - 1) {
        value /= 1024.0;
        ++unit;
    }
    return unit == 0 ? QStringLiteral("%1 %2").arg(bytes).arg(units[unit])
                     : QStringLiteral("%1 %2").arg(value, 0, 'f', 1).arg(units[unit]);
}

QString itemMeta(const MediaItem& item)
{
    QStringList parts;
    const auto date = item.premiereDate.isEmpty() ? item.productionYear : item.premiereDate;
    if (!date.isEmpty()) parts << date;
    if (!item.productionLocations.isEmpty()) parts << item.productionLocations;
    if (!item.runTime.isEmpty()) {
        parts.push_back(item.runTime);
    }
    if (!item.officialRating.isEmpty()) {
        parts.push_back(item.officialRating);
    }
    if (!item.genres.isEmpty()) {
        parts.push_back(item.genres);
    }
    return parts.join(QStringLiteral(" · "));
}

QString normalizedNumberText(const QString& value)
{
    const auto trimmed = value.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    return trimmed;
}

bool isSeriesItem(const MediaItem& item)
{
    return item.itemType.compare(QStringLiteral("Series"), Qt::CaseInsensitive) == 0;
}

bool isEpisodeItem(const MediaItem& item)
{
    return item.itemType.compare(QStringLiteral("Episode"), Qt::CaseInsensitive) == 0;
}

bool hasSeriesEpisodes(const MediaItem& item)
{
    return isSeriesItem(item) || (isEpisodeItem(item) && !item.seriesId.isEmpty());
}

void applyMissingEpisodeContext(MediaItem& item, const MediaItem& context)
{
    if (!isEpisodeItem(item) && !isEpisodeItem(context)) {
        return;
    }
    if (item.itemType.isEmpty()) {
        item.itemType = context.itemType;
    }
    if (item.seriesId.isEmpty()) {
        item.seriesId = context.seriesId;
    }
    if (item.seriesName.isEmpty()) {
        item.seriesName = context.seriesName;
    }
    if (item.seriesImageTag.isEmpty()) {
        item.seriesImageTag = context.seriesImageTag;
    }
    if (item.seriesImageUrl.isEmpty()) {
        item.seriesImageUrl = context.seriesImageUrl;
    }
    if (item.logoImageUrl.isEmpty()) {
        item.logoImageUrl = context.logoImageUrl;
    }
    if (item.backdropImageUrls.isEmpty()) {
        item.backdropImageUrls = context.backdropImageUrls;
        item.backdropImageUrl = context.backdropImageUrl;
    }
    if (item.parentId.isEmpty()) {
        item.parentId = context.parentId;
    }
    if (item.parentIndexNumber.isEmpty()) {
        item.parentIndexNumber = context.parentIndexNumber;
    }
    if (item.seasonName.isEmpty()) {
        item.seasonName = context.seasonName;
    }
}

MediaItem seriesContextFor(const MediaItem& item)
{
    auto context = item;
    if (isSeriesItem(context)) {
        context.seriesId = context.id;
        context.seriesName = context.name;
        context.seriesImageTag = context.imageTag;
        context.seriesImageUrl = context.imageUrl;
    }
    context.parentId.clear();
    context.parentIndexNumber.clear();
    context.seasonName.clear();
    return context;
}

QString normalizedLanguage(const QString& mode)
{
    if (mode == QStringLiteral("zh_CN") || mode == QStringLiteral("en_US") || mode == QStringLiteral("system")) {
        return mode;
    }
    return QStringLiteral("system");
}

QString normalizedTheme(const QString& mode)
{
    if (mode == QStringLiteral("system") || mode == QStringLiteral("dark") || mode == QStringLiteral("light")) {
        return mode;
    }
    return QStringLiteral("dark");
}

QString normalizedMediaHomeLayout(const QString& layout)
{
    return layout == QStringLiteral("traditional")
        ? QStringLiteral("traditional")
        : QStringLiteral("trendy");
}

QString normalizedPlayerLayout(const QString& layout)
{
    return layout == QStringLiteral("traditional")
        ? QStringLiteral("traditional")
        : QStringLiteral("trendy");
}

QString normalizedM3u8sVideoEncoding(const QString& value)
{
    if (value == QStringLiteral("copy") || value == QStringLiteral("h264") ||
        value == QStringLiteral("h265") || value == QStringLiteral("auto")) {
        return value;
    }
    return QStringLiteral("h264");
}

QStringList normalizedM3u8sAutoVideoCodecs(const QStringList& values)
{
    QStringList normalized;
    for (const auto& value : values) {
        const auto codec = value.trimmed().toLower();
        if ((codec == QStringLiteral("h264") || codec == QStringLiteral("h265"))
            && !normalized.contains(codec)) {
            normalized.append(codec);
        }
    }
    return normalized.isEmpty()
        ? QStringList { QStringLiteral("h264"), QStringLiteral("h265") }
        : normalized;
}

QString normalizedM3u8sAutoVideoTarget(const QString& value)
{
    return value == QStringLiteral("h265") ? QStringLiteral("h265") : QStringLiteral("h264");
}

QString normalizedM3u8sAudioEncoding(const QString& value)
{
    return value == QStringLiteral("copy") ? value : QStringLiteral("aac");
}

QString normalizedM3u8sVideoQuality(const QString& value)
{
    if (value == QStringLiteral("high") || value == QStringLiteral("balanced") ||
        value == QStringLiteral("compact")) {
        return value;
    }
    return QStringLiteral("balanced");
}

QString defaultM3u8sOutputDirectory()
{
    const std::array locations {
        QStandardPaths::writableLocation(QStandardPaths::MoviesLocation),
        QStandardPaths::writableLocation(QStandardPaths::HomeLocation),
    };
    const auto usable = std::ranges::find_if(locations, [](const QString& location) {
        const QFileInfo info(location);
        return !location.isEmpty() && info.exists() && info.isDir() && info.isWritable();
    });
    return usable == locations.end() ? QString() : QFileInfo(*usable).absoluteFilePath();
}

bool copyM3u8sPath(const QString& sourcePath, const QString& targetRoot)
{
    const QFileInfo source(sourcePath);
    if (!source.exists()) {
        return false;
    }
    if (source.isFile()) {
        if (!QDir().mkpath(targetRoot)) {
            return false;
        }
        const auto target = QDir(targetRoot).filePath(source.fileName());
        QFile::remove(target);
        return QFile::copy(source.absoluteFilePath(), target);
    }

    const auto targetDirectory = QDir(targetRoot).filePath(source.fileName());
    if (!QDir().mkpath(targetDirectory)) {
        return false;
    }
    QDirIterator iterator(source.absoluteFilePath(), QDir::Files | QDir::Dirs |
        QDir::NoDotAndDotDot | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        iterator.next();
        const auto relative = QDir(source.absoluteFilePath()).relativeFilePath(iterator.filePath());
        const auto target = QDir(targetDirectory).filePath(relative);
        if (iterator.fileInfo().isDir()) {
            if (!QDir().mkpath(target)) {
                return false;
            }
        } else {
            if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
                return false;
            }
            QFile::remove(target);
            if (!QFile::copy(iterator.filePath(), target)) {
                return false;
            }
        }
    }
    return true;
}

QString systemLanguage()
{
    const auto name = QLocale::system().name();
    return name.startsWith(QStringLiteral("zh")) ? QStringLiteral("zh_CN") : QStringLiteral("en_US");
}

QString systemTheme()
{
    if (qApp && qApp->styleHints()->colorScheme() == Qt::ColorScheme::Light) {
        return QStringLiteral("light");
    }
    return QStringLiteral("dark");
}

QString effectiveLanguage(const QString& mode)
{
    return mode == QStringLiteral("system") ? systemLanguage() : mode;
}

bool validPinText(const QString& pin)
{
    static const QRegularExpression pattern(QStringLiteral("^\\d{4,12}$"));
    return pattern.match(pin).hasMatch();
}

using TranslationEntry = std::pair<const char*, const char*>;

const QHash<QString, QString>& englishTexts()
{
    static const QHash<QString, QString> texts {
        { QStringLiteral("app.title"), QStringLiteral("Vesper") },
        { QStringLiteral("tray.show"), QStringLiteral("Show Vesper") },
        { QStringLiteral("tray.hide"), QStringLiteral("Hide Vesper") },
        { QStringLiteral("tray.quit"), QStringLiteral("Quit Vesper") },
        { QStringLiteral("tray.paused"), QStringLiteral("Paused") },
        { QStringLiteral("tray.backward"), QStringLiteral("Back 15 Seconds") },
        { QStringLiteral("tray.forward"), QStringLiteral("Forward 15 Seconds") },
        { QStringLiteral("window.minimize"), QStringLiteral("Minimize") },
        { QStringLiteral("window.maximize"), QStringLiteral("Maximize") },
        { QStringLiteral("window.restore"), QStringLiteral("Restore") },
        { QStringLiteral("window.close"), QStringLiteral("Close") },
        { QStringLiteral("nav.services"), QStringLiteral("Services") },
        { QStringLiteral("music.newest"), QStringLiteral("Listen Now") },
        { QStringLiteral("music.albums"), QStringLiteral("Albums") },
        { QStringLiteral("music.artists"), QStringLiteral("Artists") },
        { QStringLiteral("music.frequent"), QStringLiteral("Heavy Rotation") },
        { QStringLiteral("music.favorites"), QStringLiteral("Favorites") },
        { QStringLiteral("music.playlists"), QStringLiteral("Playlists") },
        { QStringLiteral("music.search"), QStringLiteral("Search results") },
        { QStringLiteral("music.library"), QStringLiteral("Library") },
        { QStringLiteral("music.find"), QStringLiteral("Artists, albums, songs") },
        { QStringLiteral("music.album"), QStringLiteral("Album") },
        { QStringLiteral("music.artist"), QStringLiteral("Artist") },
        { QStringLiteral("music.playlist"), QStringLiteral("Playlist") },
        { QStringLiteral("music.newPlaylist"), QStringLiteral("New playlist") },
        { QStringLiteral("music.addPlaylist"), QStringLiteral("Add to playlist") },
        { QStringLiteral("music.editPlaylist"), QStringLiteral("Edit playlist") },
        { QStringLiteral("music.deletePlaylist"), QStringLiteral("Delete playlist") },
        { QStringLiteral("music.removeSong"), QStringLiteral("Remove from playlist") },
        { QStringLiteral("music.deletePrompt"), QStringLiteral("Delete “%1”? The songs will stay in your library.") },
        { QStringLiteral("music.removePrompt"), QStringLiteral("Remove “%1” from this playlist?") },
        { QStringLiteral("music.playlistName"), QStringLiteral("Playlist name") },
        { QStringLiteral("music.comment"), QStringLiteral("Description") },
        { QStringLiteral("music.public"), QStringLiteral("Public playlist") },
        { QStringLiteral("music.readOnly"), QStringLiteral("Read only") },
        { QStringLiteral("music.findPlaylist"), QStringLiteral("Search playlists") },
        { QStringLiteral("music.selectSongs"), QStringLiteral("Select") },
        { QStringLiteral("music.addAlbum"), QStringLiteral("Add album to playlist") },
        { QStringLiteral("music.create"), QStringLiteral("Create") },
        { QStringLiteral("music.created"), QStringLiteral("Playlist created") },
        { QStringLiteral("music.added"), QStringLiteral("Added to playlist") },
        { QStringLiteral("music.saved"), QStringLiteral("Playlist updated") },
        { QStringLiteral("music.removed"), QStringLiteral("Song removed from playlist") },
        { QStringLiteral("music.deleted"), QStringLiteral("Playlist deleted") },
        { QStringLiteral("music.listChanged"), QStringLiteral("The playlist changed. Nothing was removed.") },
        { QStringLiteral("music.forbidden"), QStringLiteral("You do not have permission for this operation.") },
        { QStringLiteral("music.notFound"), QStringLiteral("The requested item no longer exists. Refresh and try again.") },
        { QStringLiteral("music.tooManySongs"), QStringLiteral("Select up to 50,000 songs at a time.") },
        { QStringLiteral("music.song"), QStringLiteral("Song") },
        { QStringLiteral("music.recent"), QStringLiteral("Recently Added") },
        { QStringLiteral("music.featured"), QStringLiteral("New in your library") },
        { QStringLiteral("music.shuffle"), QStringLiteral("Shuffle") },
        { QStringLiteral("music.tracks"), QStringLiteral("Songs") },
        { QStringLiteral("music.trackCount"), QStringLiteral("%1 songs") },
        { QStringLiteral("music.queue"), QStringLiteral("Play Queue") },
        { QStringLiteral("music.lyrics"), QStringLiteral("Lyrics") },
        { QStringLiteral("music.lyricsLoading"), QStringLiteral("Loading lyrics…") },
        { QStringLiteral("music.lyricsEmpty"), QStringLiteral("No lyrics available for this song") },
        { QStringLiteral("music.lyricsError"), QStringLiteral("Couldn’t load lyrics") },
        { QStringLiteral("music.retry"), QStringLiteral("Try again") },
        { QStringLiteral("music.follow"), QStringLiteral("Follow playback") },
        { QStringLiteral("music.nowPlaying"), QStringLiteral("Now Playing") },
        { QStringLiteral("music.albumCount"), QStringLiteral("%1 albums") },
        { QStringLiteral("music.open"), QStringLiteral("View album") },
        { QStringLiteral("music.empty"), QStringLiteral("Nothing here yet") },
        { QStringLiteral("music.noResults"), QStringLiteral("No matches found") },
        { QStringLiteral("music.next"), QStringLiteral("Next page") },
        { QStringLiteral("music.prev"), QStringLiteral("Previous page") },
        { QStringLiteral("music.star"), QStringLiteral("Add to favorites") },
        { QStringLiteral("music.unstar"), QStringLiteral("Remove from favorites") },
        { QStringLiteral("music.network"), QStringLiteral("Cannot reach Navidrome. Check the server URL and TLS settings.") },
        { QStringLiteral("music.auth"), QStringLiteral("Navidrome sign-in failed. Check the username and password.") },
        { QStringLiteral("music.invalid"), QStringLiteral("Invalid Subsonic response. Check the server base URL and permissions.") },
        { QStringLiteral("music.credentials"), QStringLiteral("System credential storage is unavailable. You will be asked to sign in next time.") },
        { QStringLiteral("nav.settings"), QStringLiteral("Settings") },
        { QStringLiteral("nav.history"), QStringLiteral("Stats") },
        { QStringLiteral("nav.privacy"), QStringLiteral("Privacy mode") },
        { QStringLiteral("nav.chooseSource"), QStringLiteral("Choose or add a media source") },
        { QStringLiteral("action.add"), QStringLiteral("Add") },
        { QStringLiteral("action.edit"), QStringLiteral("Edit") },
        { QStringLiteral("action.more"), QStringLiteral("More") },
        { QStringLiteral("action.done"), QStringLiteral("Done") },
        { QStringLiteral("action.refresh"), QStringLiteral("Refresh") },
        { QStringLiteral("action.back"), QStringLiteral("Back") },
        { QStringLiteral("action.backToServices"), QStringLiteral("Services") },
        { QStringLiteral("action.dismiss"), QStringLiteral("Dismiss") },
        { QStringLiteral("action.save"), QStringLiteral("Save") },
        { QStringLiteral("action.ok"), QStringLiteral("OK") },
        { QStringLiteral("action.cancel"), QStringLiteral("Cancel") },
        { QStringLiteral("action.delete"), QStringLiteral("Delete") },
        { QStringLiteral("action.upload"), QStringLiteral("Upload") },
        { QStringLiteral("action.uploadFolder"), QStringLiteral("Upload folder") },
        { QStringLiteral("action.download"), QStringLiteral("Download") },
        { QStringLiteral("action.transfers"), QStringLiteral("Transfers") },
        { QStringLiteral("action.choose"), QStringLiteral("Choose") },
        { QStringLiteral("action.play"), QStringLiteral("Play") },
        { QStringLiteral("action.viewDetails"), QStringLiteral("View details") },
        { QStringLiteral("action.continue"), QStringLiteral("Continue") },
        { QStringLiteral("action.pause"), QStringLiteral("Pause") },
        { QStringLiteral("action.resume"), QStringLiteral("Resume") },
        { QStringLiteral("action.stop"), QStringLiteral("Stop") },
        { QStringLiteral("action.exitPlayback"), QStringLiteral("Exit") },
        { QStringLiteral("action.fullscreen"), QStringLiteral("Fullscreen") },
        { QStringLiteral("action.pictureInPicture"), QStringLiteral("Mini player") },
        { QStringLiteral("action.restorePlayer"), QStringLiteral("Return to player") },
        { QStringLiteral("action.pinPlayer"), QStringLiteral("Keep on top") },
        { QStringLiteral("action.unpinPlayer"), QStringLiteral("Unpin window") },
        { QStringLiteral("player.windowMoveFailed"), QStringLiteral("Could not move the video to the other window.") },
        { QStringLiteral("action.exitFullscreen"), QStringLiteral("Exit Fullscreen") },
        { QStringLiteral("action.forward15"), QStringLiteral("+15s") },
        { QStringLiteral("action.rewind15"), QStringLiteral("-15s") },
        { QStringLiteral("action.previous"), QStringLiteral("Previous") },
        { QStringLiteral("action.next"), QStringLiteral("Next") },
        { QStringLiteral("dialog.passwordTitle"), QStringLiteral("Password required") },
        { QStringLiteral("dialog.errorTitle"), QStringLiteral("Error") },
        { QStringLiteral("dialog.errorSummary"), QStringLiteral("Something went wrong") },
        { QStringLiteral("dialog.errorHint"), QStringLiteral("Review the details below, then try again.") },
        { QStringLiteral("error.genericSummary"), QStringLiteral("The operation could not be completed") },
        { QStringLiteral("error.genericHint"), QStringLiteral("Check the information and try again. If it continues, copy the technical details when contacting support.") },
        { QStringLiteral("error.genericTitle"), QStringLiteral("Operation failed") },
        { QStringLiteral("error.validationTitle"), QStringLiteral("Check your information") },
        { QStringLiteral("error.networkTitle"), QStringLiteral("Connection problem") },
        { QStringLiteral("error.authenticationTitle"), QStringLiteral("Sign-in problem") },
        { QStringLiteral("error.fileTitle"), QStringLiteral("File access problem") },
        { QStringLiteral("error.playbackTitle"), QStringLiteral("Playback problem") },
        { QStringLiteral("error.packagingTitle"), QStringLiteral("Packaging problem") },
        { QStringLiteral("error.validationSummary"), QStringLiteral("Some information needs attention") },
        { QStringLiteral("error.validationHint"), QStringLiteral("Review the selected values and required fields, then try again.") },
        { QStringLiteral("error.networkSummary"), QStringLiteral("The network request did not complete") },
        { QStringLiteral("error.networkHint"), QStringLiteral("Check the server address and network connection, then try again.") },
        { QStringLiteral("error.authenticationSummary"), QStringLiteral("The server did not accept the credentials") },
        { QStringLiteral("error.authenticationHint"), QStringLiteral("Check the username, password, and server permissions.") },
        { QStringLiteral("error.fileSummary"), QStringLiteral("The file or folder could not be used") },
        { QStringLiteral("error.fileHint"), QStringLiteral("Make sure the path exists and the application has permission to access it.") },
        { QStringLiteral("error.playbackSummary"), QStringLiteral("This media could not be played") },
        { QStringLiteral("error.playbackHint"), QStringLiteral("Try another source or check that the media is available and supported.") },
        { QStringLiteral("error.packagingSummary"), QStringLiteral("The video could not be packaged") },
        { QStringLiteral("error.packagingHint"), QStringLiteral("For MPEG-TS packaging, choose H.264 or H.265 encoding instead of copying an incompatible video stream.") },
        { QStringLiteral("error.details"), QStringLiteral("Technical details") },
        { QStringLiteral("error.copyDetails"), QStringLiteral("Copy details") },
        { QStringLiteral("error.detailsCopied"), QStringLiteral("Copied") },
        { QStringLiteral("dialog.serviceTitle"), QStringLiteral("Service") },
        { QStringLiteral("dialog.deleteTitle"), QStringLiteral("Delete service") },
        { QStringLiteral("dialog.deletePrompt"), QStringLiteral("Remove this service card?") },
        { QStringLiteral("dialog.deleteLocalData"), QStringLiteral("Also delete local token and cached data") },
        { QStringLiteral("dialog.exitPlaybackTitle"), QStringLiteral("Exit playback?") },
        { QStringLiteral("dialog.exitPlaybackPrompt"), QStringLiteral("Playback will stop and you will return to the previous page.") },
        { QStringLiteral("dialog.overviewTitle"), QStringLiteral("Overview") },
        { QStringLiteral("form.serviceName"), QStringLiteral("Service name") },
        { QStringLiteral("form.serverUrl"), QStringLiteral("https://server.example.com") },
        { QStringLiteral("form.webDavEndpoint"), QStringLiteral("https://server.example.com/webdav/") },
        { QStringLiteral("form.username"), QStringLiteral("Username") },
        { QStringLiteral("form.password"), QStringLiteral("Password") },
        { QStringLiteral("form.autoLogin"), QStringLiteral("Auto login") },
        { QStringLiteral("form.selfSigned"), QStringLiteral("Allow self-signed certificates") },
        { QStringLiteral("iptv.selectFile"), QStringLiteral("Select IPTV playlist") },
        { QStringLiteral("iptv.filePlaceholder"), QStringLiteral("M3U or M3U8 playlist file") },
        { QStringLiteral("iptv.chooseFile"), QStringLiteral("Choose file") },
        { QStringLiteral("iptv.playlist"), QStringLiteral("Playlist") },
        { QStringLiteral("iptv.localFile"), QStringLiteral("Local file") },
        { QStringLiteral("iptv.title"), QStringLiteral("IPTV Channels") },
        { QStringLiteral("iptv.channels"), QStringLiteral("channels") },
        { QStringLiteral("iptv.playerChannels"), QStringLiteral("Channels") },
        { QStringLiteral("iptv.nowPlaying"), QStringLiteral("On air") },
        { QStringLiteral("iptv.search"), QStringLiteral("Search channels") },
        { QStringLiteral("iptv.allGroups"), QStringLiteral("All") },
        { QStringLiteral("iptv.noChannels"), QStringLiteral("No channels found") },
        { QStringLiteral("iptv.streamCount"), QStringLiteral("%1 sources") },
        { QStringLiteral("settings.iptv"), QStringLiteral("IPTV") },
        { QStringLiteral("settings.iptvStreamPreference"), QStringLiteral("IPTV source preference") },
        { QStringLiteral("iptv.preferenceQuality"), QStringLiteral("Prefer high quality") },
        { QStringLiteral("iptv.playbackStreams"), QStringLiteral("Streams") },
        { QStringLiteral("iptv.routeLabel"), QStringLiteral("Stream %1") },
        { QStringLiteral("iptv.probe.waiting"), QStringLiteral("Waiting to probe") },
        { QStringLiteral("iptv.probe.running"), QStringLiteral("Detecting resolution…") },
        { QStringLiteral("iptv.probe.timeout"), QStringLiteral("Probe timed out; retry by reopening") },
        { QStringLiteral("iptv.probe.unavailable"), QStringLiteral("Connection failed") },
        { QStringLiteral("iptv.probe.unsupported"), QStringLiteral("Detect this protocol during playback") },
        { QStringLiteral("iptv.probe.encrypted"), QStringLiteral("Encrypted stream; detect during playback") },
        { QStringLiteral("iptv.probe.tool-missing"), QStringLiteral("FFprobe is required to detect resolution") },
        { QStringLiteral("iptv.probe.tool-error"), QStringLiteral("Unable to start the media probe") },
        { QStringLiteral("iptv.probe.sample-incomplete"), QStringLiteral("Sample contains no video dimensions") },
        { QStringLiteral("iptv.probe.audio-only"), QStringLiteral("Audio stream; no video resolution") },
        { QStringLiteral("iptv.probe.range-unsupported"), QStringLiteral("Server does not support the required byte range") },
        { QStringLiteral("iptv.probe.probe-limit"), QStringLiteral("Probe resource limit reached") },
        { QStringLiteral("iptv.routeUnavailable"), QStringLiteral("Temporarily unavailable") },
        { QStringLiteral("iptv.allStreamsFailed"), QStringLiteral("All streams for this channel failed. Select a stream to retry.") },
        { QStringLiteral("iptv.preferenceDataSaver"), QStringLiteral("Prefer lower data use") },
        { QStringLiteral("webdav.title"), QStringLiteral("WebDAV Files") },
        { QStringLiteral("webdav.newFolder"), QStringLiteral("New folder") },
        { QStringLiteral("webdav.folderName"), QStringLiteral("Folder name") },
        { QStringLiteral("webdav.createFolder"), QStringLiteral("Create") },
        { QStringLiteral("webdav.creatingFolder"), QStringLiteral("Creating...") },
        { QStringLiteral("webdav.invalidFolderName"), QStringLiteral("Enter a folder name without /, \\, control characters, or . and ..") },
        { QStringLiteral("webdav.folderExists"), QStringLiteral("A file or folder with this name already exists, or the server does not allow folder creation (HTTP 405)") },
        { QStringLiteral("webdav.empty"), QStringLiteral("This folder is empty") },
        { QStringLiteral("webdav.videoEmpty"), QStringLiteral("No videos in this folder") },
        { QStringLiteral("webdav.audioEmpty"), QStringLiteral("No audio files in this folder") },
        { QStringLiteral("webdav.displayMode"), QStringLiteral("View") },
        { QStringLiteral("webdav.showM3u8sIdentifier"), QStringLiteral("Show M3U8S identifier") },
        { QStringLiteral("webdav.showM3u8sSourceFileName"), QStringLiteral("Show original filename") },
        { QStringLiteral("webdav.originalFileName"), QStringLiteral("Original") },
        { QStringLiteral("webdav.modeDefault"), QStringLiteral("Default") },
        { QStringLiteral("webdav.modeVideo"), QStringLiteral("Video") },
        { QStringLiteral("webdav.modeAudio"), QStringLiteral("Audio") },
        { QStringLiteral("webdav.videoModeHint"), QStringLiteral("Videos in this folder only") },
        { QStringLiteral("webdav.audioModeHint"), QStringLiteral("Play audio from this folder") },
        { QStringLiteral("webdav.repeatOff"), QStringLiteral("Play in order") },
        { QStringLiteral("webdav.repeatOne"), QStringLiteral("Repeat current track") },
        { QStringLiteral("webdav.repeatAll"), QStringLiteral("Repeat queue") },
        { QStringLiteral("webdav.openAudioPlayer"), QStringLiteral("Open audio player") },
        { QStringLiteral("webdav.folder"), QStringLiteral("Folder") },
        { QStringLiteral("webdav.video"), QStringLiteral("Video") },
        { QStringLiteral("webdav.audio"), QStringLiteral("Audio") },
        { QStringLiteral("webdav.loadingFolder"), QStringLiteral("Loading folder...") },
        { QStringLiteral("webdav.loadingHint"), QStringLiteral("Reading remote directory") },
        { QStringLiteral("webdav.preparingPlayback"), QStringLiteral("Preparing playback...") },
        { QStringLiteral("webdav.preparingHint"), QStringLiteral("Loading stream metadata") },
        { QStringLiteral("webdav.defaultDownload"), QStringLiteral("Default download folder") },
        { QStringLiteral("webdav.noDownloadFolder"), QStringLiteral("Ask every time") },
        { QStringLiteral("webdav.spaceWarningTitle"), QStringLiteral("Storage check") },
        { QStringLiteral("webdav.spaceWarning"), QStringLiteral("Download size is %1, available disk space is %2. Continue anyway?") },
        { QStringLiteral("webdav.unknownSizeWarning"), QStringLiteral("The total download size could not be confirmed. Continue anyway?") },
        { QStringLiteral("webdav.tsslRestore"), QStringLiteral("Restore TSSL") },
        { QStringLiteral("webdav.tsslExport"), QStringLiteral("Export TSSL") },
        { QStringLiteral("webdav.tsslRestored"), QStringLiteral("TSSL restored to local secure storage") },
        { QStringLiteral("webdav.tsslExported"), QStringLiteral("TSSL export completed") },
        { QStringLiteral("webdav.tsslAlreadyExists"), QStringLiteral("This TSSL already exists") },
        { QStringLiteral("webdav.library"), QStringLiteral("Library") },
        { QStringLiteral("webdav.sectionAll"), QStringLiteral("All Files") },
        { QStringLiteral("webdav.sectionVideo"), QStringLiteral("Videos") },
        { QStringLiteral("webdav.sectionAudio"), QStringLiteral("Music") },
        { QStringLiteral("webdav.sectionFavorites"), QStringLiteral("Favorites") },
        { QStringLiteral("webdav.sectionRecent"), QStringLiteral("Recent") },
        { QStringLiteral("webdav.storageSpace"), QStringLiteral("Storage") },
        { QStringLiteral("webdav.storageUsed"), QStringLiteral("%1 used of %2") },
        { QStringLiteral("webdav.storageAvailable"), QStringLiteral("%1 available") },
        { QStringLiteral("webdav.searchPlaceholder"), QStringLiteral("Search current folder...") },
        { QStringLiteral("webdav.pathPlaceholder"), QStringLiteral("Enter folder path...") },
        { QStringLiteral("webdav.sort"), QStringLiteral("Sort") },
        { QStringLiteral("webdav.sortName"), QStringLiteral("Name") },
        { QStringLiteral("webdav.sortModified"), QStringLiteral("Date Modified") },
        { QStringLiteral("webdav.sortSize"), QStringLiteral("Size") },
        { QStringLiteral("webdav.sortType"), QStringLiteral("Type") },
        { QStringLiteral("webdav.sortAsc"), QStringLiteral("Ascending") },
        { QStringLiteral("webdav.sortDesc"), QStringLiteral("Descending") },
        { QStringLiteral("webdav.layoutList"), QStringLiteral("List") },
        { QStringLiteral("webdav.layoutGrid"), QStringLiteral("Grid") },
        { QStringLiteral("webdav.densityStandard"), QStringLiteral("Standard rows") },
        { QStringLiteral("webdav.densityCompact"), QStringLiteral("Compact rows") },
        { QStringLiteral("webdav.moreActions"), QStringLiteral("More actions") },
        { QStringLiteral("webdav.colName"), QStringLiteral("Name") },
        { QStringLiteral("webdav.colModified"), QStringLiteral("Modified") },
        { QStringLiteral("webdav.colSize"), QStringLiteral("Size") },
        { QStringLiteral("webdav.colType"), QStringLiteral("Type") },
        { QStringLiteral("webdav.colActions"), QStringLiteral("Actions") },
        { QStringLiteral("webdav.typeSubtitle"), QStringLiteral("Subtitle") },
        { QStringLiteral("webdav.typeImage"), QStringLiteral("Image") },
        { QStringLiteral("webdav.typeFile"), QStringLiteral("File") },
        { QStringLiteral("webdav.typeEncrypted"), QStringLiteral("Encrypted Video") },
        { QStringLiteral("webdav.foldersHeading"), QStringLiteral("Folders") },
        { QStringLiteral("webdav.videosHeading"), QStringLiteral("Videos") },
        { QStringLiteral("webdav.tracksHeading"), QStringLiteral("Tracks") },
        { QStringLiteral("webdav.continueWatching"), QStringLiteral("Continue Watching") },
        { QStringLiteral("webdav.remainingTime"), QStringLiteral("%1 left") },
        { QStringLiteral("webdav.playAll"), QStringLiteral("Play All") },
        { QStringLiteral("webdav.shufflePlay"), QStringLiteral("Shuffle") },
        { QStringLiteral("webdav.nowPlaying"), QStringLiteral("Now Playing") },
        { QStringLiteral("webdav.details"), QStringLiteral("Details") },
        { QStringLiteral("webdav.open"), QStringLiteral("Open") },
        { QStringLiteral("webdav.play"), QStringLiteral("Play") },
        { QStringLiteral("webdav.resume"), QStringLiteral("Resume") },
        { QStringLiteral("webdav.favorite"), QStringLiteral("Add to Favorites") },
        { QStringLiteral("webdav.unfavorite"), QStringLiteral("Remove from Favorites") },
        { QStringLiteral("webdav.copyIdentifier"), QStringLiteral("Copy identifier") },
        { QStringLiteral("webdav.copied"), QStringLiteral("Copied") },
        { QStringLiteral("webdav.path"), QStringLiteral("Path") },
        { QStringLiteral("webdav.storageFileName"), QStringLiteral("Storage filename") },
        { QStringLiteral("webdav.progress"), QStringLiteral("Progress") },
        { QStringLiteral("webdav.mediaInfo"), QStringLiteral("Media") },
        { QStringLiteral("webdav.mediaInfoLoading"), QStringLiteral("Reading media information…") },
        { QStringLiteral("webdav.bitrate"), QStringLiteral("Bitrate") },
        { QStringLiteral("webdav.tracks"), QStringLiteral("Tracks") },
        { QStringLiteral("webdav.audioTracks"), QStringLiteral("audio") },
        { QStringLiteral("webdav.subtitleTracks"), QStringLiteral("subtitles") },
        { QStringLiteral("webdav.completed"), QStringLiteral("Completed") },
        { QStringLiteral("webdav.searchEmpty"), QStringLiteral("No files match \"%1\"") },
        { QStringLiteral("webdav.clearSearch"), QStringLiteral("Clear search") },
        { QStringLiteral("webdav.retry"), QStringLiteral("Retry") },
        { QStringLiteral("webdav.goBack"), QStringLiteral("Go back") },
        { QStringLiteral("webdav.goForward"), QStringLiteral("Go forward") },
        { QStringLiteral("webdav.favoritesEmpty"), QStringLiteral("No favorite files or folders yet") },
        { QStringLiteral("webdav.recentEmpty"), QStringLiteral("No recent items yet") },
        { QStringLiteral("webdav.clearRecent"), QStringLiteral("Clear recent") },
        { QStringLiteral("webdav.removeEntry"), QStringLiteral("Remove") },
        { QStringLiteral("webdav.uploadMenu"), QStringLiteral("Upload") },
        { QStringLiteral("webdav.uploadFiles"), QStringLiteral("Upload files") },
        { QStringLiteral("webdav.uploadFolder"), QStringLiteral("Upload folder") },
        { QStringLiteral("webdav.editPath"), QStringLiteral("Edit path") },
        { QStringLiteral("webdav.accountPrefix"), QStringLiteral("WebDAV") },
        { QStringLiteral("transfers.title"), QStringLiteral("Transfers") },
        { QStringLiteral("transfers.subtitle"), QStringLiteral("Download queue and recent activity") },
        { QStringLiteral("transfers.detailsSubtitle"), QStringLiteral("File progress for this download") },
        { QStringLiteral("transfers.empty"), QStringLiteral("No transfer tasks") },
        { QStringLiteral("transfers.emptyHint"), QStringLiteral("Downloads and uploads will appear here") },
        { QStringLiteral("transfers.emptyDetails"), QStringLiteral("This download contains no file tasks") },
        { QStringLiteral("transfers.emptyFiltered"), QStringLiteral("No files match this status") },
        { QStringLiteral("transfers.emptyFilteredHint"), QStringLiteral("This download has no files in the selected state") },
        { QStringLiteral("transfers.filterAll"), QStringLiteral("All") },
        { QStringLiteral("transfers.filterIncomplete"), QStringLiteral("Incomplete") },
        { QStringLiteral("transfers.filterCompleted"), QStringLiteral("Completed") },
        { QStringLiteral("transfers.filterFailed"), QStringLiteral("Failed") },
        { QStringLiteral("transfers.filterCanceled"), QStringLiteral("Canceled") },
        { QStringLiteral("transfers.files"), QStringLiteral("files") },
        { QStringLiteral("transfers.pending"), QStringLiteral("Pending") },
        { QStringLiteral("transfers.completed"), QStringLiteral("Completed") },
        { QStringLiteral("transfers.failed"), QStringLiteral("Failed / canceled") },
        { QStringLiteral("transfers.speed"), QStringLiteral("Current speed") },
        { QStringLiteral("transfers.averageSpeed"), QStringLiteral("Average speed") },
        { QStringLiteral("transfers.downloadRate"), QStringLiteral("Download") },
        { QStringLiteral("transfers.uploadRate"), QStringLiteral("Upload") },
        { QStringLiteral("transfers.remainingDownload"), QStringLiteral("Remaining download") },
        { QStringLiteral("transfers.remainingUpload"), QStringLiteral("Remaining upload") },
        { QStringLiteral("transfers.remainingSwitchHint"), QStringLiteral("Click to switch between remaining download and upload") },
        // Humanized copies of TransferManager's machine detail strings; the raw
        // English values stay in the model for logs and as the regex source.
        { QStringLiteral("transfers.detailWaiting"), QStringLiteral("Waiting") },
        { QStringLiteral("transfers.detailRunning"), QStringLiteral("Running") },
        { QStringLiteral("transfers.detailPaused"), QStringLiteral("Paused") },
        { QStringLiteral("transfers.detailCanceled"), QStringLiteral("Canceled") },
        { QStringLiteral("transfers.retryAttempt"), QStringLiteral("Retry attempt %1/%2") },
        { QStringLiteral("transfers.retryingIn"), QStringLiteral("Retrying in %1 s (attempt %2/%3): %4") },
        { QStringLiteral("transfers.filesProgress"), QStringLiteral("%1 / %2 files") },
        { QStringLiteral("transfers.unknown"), QStringLiteral("Calculating") },
        { QStringLiteral("transfers.finishAt"), QStringLiteral("finish at %1") },
        { QStringLiteral("transfers.openDetails"), QStringLiteral("View file progress") },
        { QStringLiteral("transfers.clearFinished"), QStringLiteral("Clear finished") },
        { QStringLiteral("transfers.statusQueued"), QStringLiteral("Queued") },
        { QStringLiteral("transfers.statusRunning"), QStringLiteral("Downloading") },
        { QStringLiteral("transfers.statusUploading"), QStringLiteral("Uploading") },
        { QStringLiteral("transfers.statusCreatingFolder"), QStringLiteral("Creating folder") },
        { QStringLiteral("transfers.statusPaused"), QStringLiteral("Paused") },
        { QStringLiteral("transfers.statusRetrying"), QStringLiteral("Retrying") },
        { QStringLiteral("transfers.statusDone"), QStringLiteral("Completed") },
        { QStringLiteral("transfers.statusFailed"), QStringLiteral("Failed") },
        { QStringLiteral("transfers.statusCanceled"), QStringLiteral("Canceled") },
        { QStringLiteral("transfers.pause"), QStringLiteral("Pause") },
        { QStringLiteral("transfers.resume"), QStringLiteral("Resume") },
        { QStringLiteral("transfers.pauseUpload"), QStringLiteral("Pause upload") },
        { QStringLiteral("transfers.resumeUpload"), QStringLiteral("Resume upload") },
        { QStringLiteral("transfers.retryTask"), QStringLiteral("Retry all failed or canceled files") },
        { QStringLiteral("transfers.retryFile"), QStringLiteral("Retry this file") },
        { QStringLiteral("transfers.retryUpload"), QStringLiteral("Re-upload this file") },
        { QStringLiteral("transfers.cancelTask"), QStringLiteral("Cancel task and delete local files") },
        { QStringLiteral("transfers.cancelFile"), QStringLiteral("Cancel file and delete local file") },
        { QStringLiteral("transfers.cancelUpload"), QStringLiteral("Cancel upload and keep local file") },
        { QStringLiteral("status.autoLogin"), QStringLiteral("Auto login") },
        { QStringLiteral("status.passwordRequired"), QStringLiteral("Password required") },
        { QStringLiteral("status.ready"), QStringLiteral("Ready") },
        { QStringLiteral("status.noSession"), QStringLiteral("No session") },
        { QStringLiteral("status.openingService"), QStringLiteral("Opening service") },
        { QStringLiteral("empty.noServices"), QStringLiteral("No services yet") },
        { QStringLiteral("empty.addService"), QStringLiteral("Add service") },
        { QStringLiteral("local.title"), QStringLiteral("Local Playback") },
        { QStringLiteral("local.subtitle"), QStringLiteral("Browse and play videos stored on this device") },
        { QStringLiteral("local.builtIn"), QStringLiteral("Built in") },
        { QStringLiteral("local.folderCount"), QStringLiteral("%1 folders") },
        { QStringLiteral("local.addFolder"), QStringLiteral("Add folder") },
        { QStringLiteral("local.foldersTitle"), QStringLiteral("Video folders") },
        { QStringLiteral("local.foldersSubtitle"), QStringLiteral("Only the selected folder is browsed; no metadata or posters are generated") },
        { QStringLiteral("local.noFolders"), QStringLiteral("No local folders added") },
        { QStringLiteral("local.noFoldersHint"), QStringLiteral("Add a folder that contains video files") },
        { QStringLiteral("local.folderUnavailable"), QStringLiteral("This folder is unavailable or cannot be read") },
        { QStringLiteral("local.fileUnavailable"), QStringLiteral("This video file is no longer available") },
        { QStringLiteral("local.unavailable"), QStringLiteral("Unavailable") },
        { QStringLiteral("local.available"), QStringLiteral("Available") },
        { QStringLiteral("local.remove"), QStringLiteral("Remove") },
        { QStringLiteral("local.back"), QStringLiteral("Back") },
        { QStringLiteral("local.noVideos"), QStringLiteral("No folders or videos here") },
        { QStringLiteral("local.noVideosHint"), QStringLiteral("Supported video files will appear automatically") },
        { QStringLiteral("local.loading"), QStringLiteral("Reading local folder") },
        { QStringLiteral("local.folder"), QStringLiteral("Folder") },
        { QStringLiteral("local.video"), QStringLiteral("Video") },
        { QStringLiteral("local.dropVideo"), QStringLiteral("Drop video to play") },
        { QStringLiteral("local.dropVideoHint"), QStringLiteral("Release to open this local video") },
        { QStringLiteral("local.dropUnsupported"), QStringLiteral("Drop a supported local video file") },
        { QStringLiteral("link.title"), QStringLiteral("Link Playback") },
        { QStringLiteral("link.subtitle"), QStringLiteral("Play direct HTTP/HTTPS media and HLS streams") },
        { QStringLiteral("link.protocols"), QStringLiteral("HTTP/HTTPS · HLS") },
        { QStringLiteral("link.formTitle"), QStringLiteral("Open a media link") },
        { QStringLiteral("link.formSubtitle"), QStringLiteral("Paste a direct media URL or an HLS manifest and play it with the built-in player") },
        { QStringLiteral("link.address"), QStringLiteral("Playback link") },
        { QStringLiteral("link.placeholder"), QStringLiteral("https://media.example.com/video.mp4 or index.m3u8") },
        { QStringLiteral("link.playNow"), QStringLiteral("Play now") },
        { QStringLiteral("link.supportedHint"), QStringLiteral("Direct media URLs and HLS manifests are supported. IPTV channel lists should be added through IPTV.") },
        { QStringLiteral("link.historyStorage"), QStringLiteral("Played links are saved locally so you can open them again from history.") },
        { QStringLiteral("link.historyTitle"), QStringLiteral("Playback history") },
        { QStringLiteral("link.historySubtitle"), QStringLiteral("Saved by playback date. Select a record to play it again.") },
        { QStringLiteral("link.historyEmpty"), QStringLiteral("No link playback history yet") },
        { QStringLiteral("link.playAgain"), QStringLiteral("Play again") },
        { QStringLiteral("link.deleteHistory"), QStringLiteral("Delete") },
        { QStringLiteral("link.historyLoadFailed"), QStringLiteral("Unable to load link playback history") },
        { QStringLiteral("link.historyDeleteFailed"), QStringLiteral("Unable to delete the history record") },
        { QStringLiteral("link.historyInvalid"), QStringLiteral("This saved playback link is no longer valid") },
        { QStringLiteral("link.mediaType"), QStringLiteral("Link Stream") },
        { QStringLiteral("link.errorEmpty"), QStringLiteral("Enter a playback link") },
        { QStringLiteral("link.errorTooLong"), QStringLiteral("The playback link is too long") },
        { QStringLiteral("link.errorInvalid"), QStringLiteral("Enter a valid absolute HTTP or HTTPS link") },
        { QStringLiteral("link.errorScheme"), QStringLiteral("Only HTTP and HTTPS playback links are supported") },
        { QStringLiteral("link.errorHost"), QStringLiteral("The playback link must include a host") },
        { QStringLiteral("link.errorCredentials"), QStringLiteral("Credentials embedded in playback links are not supported") },
        { QStringLiteral("globalHistory.title"), QStringLiteral("Global History") },
        { QStringLiteral("globalHistory.subtitle"), QStringLiteral("Playback history across every media source") },
        { QStringLiteral("globalHistory.cardSubtitle"), QStringLiteral("Continue watching from any connected source") },
        { QStringLiteral("globalHistory.builtIn"), QStringLiteral("All sources") },
        { QStringLiteral("m3u8s.title"), QStringLiteral("M3U8S Video Manager") },
        { QStringLiteral("m3u8s.subtitle"), QStringLiteral("Create encrypted HLS packages and manage local TSSL keys") },
        { QStringLiteral("m3u8s.cardSubtitle"), QStringLiteral("AES-256-GCM packaging and local key storage") },
        { QStringLiteral("m3u8s.builtIn"), QStringLiteral("Secure HLS") },
        { QStringLiteral("m3u8s.packageCount"), QStringLiteral("%1 TSSL packages") },
        { QStringLiteral("m3u8s.createTitle"), QStringLiteral("Create encrypted video packages") },
        { QStringLiteral("m3u8s.createSubtitle"), QStringLiteral("Choose one or more local videos. Each upload-ready output contains an M3U8S manifest and authenticated TS segments; its TSSL keys stay on this device.") },
        { QStringLiteral("m3u8s.createAction"), QStringLiteral("Choose videos or folders") },
        { QStringLiteral("m3u8s.sourceDialogTitle"), QStringLiteral("Choose packaging sources") },
        { QStringLiteral("m3u8s.addVideos"), QStringLiteral("Add videos") },
        { QStringLiteral("m3u8s.addFolder"), QStringLiteral("Add folders") },
        { QStringLiteral("m3u8s.chooseFolders"), QStringLiteral("Choose folders") },
        { QStringLiteral("m3u8s.startCreating"), QStringLiteral("Start creating") },
        { QStringLiteral("m3u8s.noSelectedSources"), QStringLiteral("Add one or more videos or folders. Folders are scanned recursively.") },
        { QStringLiteral("m3u8s.selectedSourceCount"), QStringLiteral("%1 selected sources") },
        { QStringLiteral("action.remove"), QStringLiteral("Remove") },
        { QStringLiteral("m3u8s.phase.discovering"), QStringLiteral("Scanning folders and preparing the output structure") },
        { QStringLiteral("m3u8s.discoveringStatus"), QStringLiteral("Scanning selected folders for supported videos...") },
        { QStringLiteral("m3u8s.videoFiles"), QStringLiteral("Video files (*.mp4 *.mkv *.mov *.avi *.webm *.m4v *.ts *.mts *.m2ts)") },
        { QStringLiteral("m3u8s.invalidVideo"), QStringLiteral("One or more selected videos are unavailable or not local files") },
        { QStringLiteral("m3u8s.outputDirectory"), QStringLiteral("Output folder") },
        { QStringLiteral("m3u8s.outputTarget"), QStringLiteral("Output target") },
        { QStringLiteral("m3u8s.outputLocal"), QStringLiteral("Local folder") },
        { QStringLiteral("m3u8s.outputWebDav"), QStringLiteral("WebDAV folder") },
        { QStringLiteral("m3u8s.chooseRemoteFolder"), QStringLiteral("Choose remote folder") },
        { QStringLiteral("m3u8s.fallbackDirectory"), QStringLiteral("Local fallback") },
        { QStringLiteral("m3u8s.temporaryDirectory"), QStringLiteral("Temporary folder") },
        { QStringLiteral("m3u8s.temporaryDirectoryUnset"), QStringLiteral("Choose a custom temporary folder") },
        { QStringLiteral("m3u8s.keepSuccessfulLocal"), QStringLiteral("Keep successfully uploaded packages locally") },
        { QStringLiteral("m3u8s.uploadProgress"), QStringLiteral("WebDAV upload") },
        { QStringLiteral("m3u8s.remoteFolderTitle"), QStringLiteral("Choose a WebDAV folder") },
        { QStringLiteral("m3u8s.webDavService"), QStringLiteral("WebDAV service") },
        { QStringLiteral("m3u8s.remoteBack"), QStringLiteral("Back") },
        { QStringLiteral("m3u8s.useRemoteFolder"), QStringLiteral("Use this folder") },
        { QStringLiteral("m3u8s.chooseFolder"), QStringLiteral("Choose folder") },
        { QStringLiteral("m3u8s.containerFormat"), QStringLiteral("Output format") },
        { QStringLiteral("m3u8s.formatM3u8s"), QStringLiteral("M3U8S directory (legacy compatible)") },
        { QStringLiteral("m3u8s.formatM3u8sp"), QStringLiteral("M3U8SP single file (recommended)") },
        { QStringLiteral("m3u8s.videoEncoding"), QStringLiteral("Video encoding") },
        { QStringLiteral("m3u8s.audioEncoding"), QStringLiteral("Audio encoding") },
        { QStringLiteral("m3u8s.videoQuality"), QStringLiteral("Video quality") },
        { QStringLiteral("m3u8s.encodingCopy"), QStringLiteral("Keep original (stream copy)") },
        { QStringLiteral("m3u8s.encodingH264"), QStringLiteral("H.264 (AVC)") },
        { QStringLiteral("m3u8s.encodingH265"), QStringLiteral("H.265 (HEVC)") },
        { QStringLiteral("m3u8s.encodingAuto"), QStringLiteral("Automatic (copy selected codecs)") },
        { QStringLiteral("m3u8s.autoCopyCodecs"), QStringLiteral("Keep these input codecs without re-encoding") },
        { QStringLiteral("m3u8s.autoTarget"), QStringLiteral("Encode other videos as") },
        { QStringLiteral("m3u8s.autoCodecH264"), QStringLiteral("H.264") },
        { QStringLiteral("m3u8s.autoCodecH265"), QStringLiteral("H.265") },
        { QStringLiteral("m3u8s.audioAac"), QStringLiteral("AAC") },
        { QStringLiteral("m3u8s.qualityHigh"), QStringLiteral("High quality") },
        { QStringLiteral("m3u8s.qualityBalanced"), QStringLiteral("Balanced") },
        { QStringLiteral("m3u8s.qualityCompact"), QStringLiteral("Smaller file") },
        { QStringLiteral("m3u8s.segmentDuration"), QStringLiteral("Segment duration") },
        { QStringLiteral("m3u8s.parallelJobs"), QStringLiteral("Parallel packaging jobs") },
        { QStringLiteral("m3u8s.seconds"), QStringLiteral("%1 seconds") },
        { QStringLiteral("m3u8s.jobs"), QStringLiteral("%1 jobs") },
        { QStringLiteral("m3u8s.ffmpegReady"), QStringLiteral("FFmpeg ready") },
        { QStringLiteral("m3u8s.ffmpegMissing"), QStringLiteral("FFmpeg not found") },
        { QStringLiteral("m3u8s.ffmpegProbing"), QStringLiteral("Checking FFmpeg") },
        { QStringLiteral("m3u8s.ffmpegIncompatible"), QStringLiteral("FFmpeg unusable") },
        { QStringLiteral("m3u8s.ffmpegWarning.title"), QStringLiteral("FFmpeg is unavailable") },
        { QStringLiteral("m3u8s.ffmpegWarning.intro"), QStringLiteral("Vesper could not find a usable FFmpeg, so M3U8S video packaging is disabled. Playback and every other feature keep working normally.") },
        { QStringLiteral("m3u8s.ffmpegWarning.reason"), QStringLiteral("Reason: %1") },
        { QStringLiteral("m3u8s.ffmpegWarning.requirement"), QStringLiteral("M3U8S packaging only requires FFmpeg 5.0 or newer; any current shared build works. Missing encoders are reported by the packaging job itself.") },
        { QStringLiteral("m3u8s.ffmpegWarning.action"), QStringLiteral("Install FFmpeg and make sure ffmpeg is on your PATH, place it next to Vesper, or pick the executable yourself on the M3U8S page.") },
        { QStringLiteral("m3u8s.ffmpegWarning.download"), QStringLiteral("Open FFmpeg downloads") },
        { QStringLiteral("m3u8s.ffmpegPath"), QStringLiteral("FFmpeg path") },
        { QStringLiteral("m3u8s.ffmpegPathAuto"), QStringLiteral("Auto-detect (application folder and PATH)") },
        { QStringLiteral("m3u8s.chooseFfmpeg"), QStringLiteral("Select FFmpeg") },
        { QStringLiteral("m3u8s.ffmpegPathClear"), QStringLiteral("Auto-detect") },
        { QStringLiteral("m3u8s.ffmpegReprobe"), QStringLiteral("Re-check") },
        { QStringLiteral("m3u8s.ffmpegPathEffective"), QStringLiteral("In use: %1") },
        { QStringLiteral("m3u8s.ffmpegPathLast"), QStringLiteral("Last probed binary: %1") },
        { QStringLiteral("m3u8s.ffmpegPathLocked"), QStringLiteral("The FFmpeg path cannot change while a packaging job is running.") },
        { QStringLiteral("m3u8s.ffmpegPathIgnored"), QStringLiteral("The selected FFmpeg is missing or not executable, so auto-detection is used instead: %1") },
        { QStringLiteral("m3u8s.ffmpegPathNone"), QStringLiteral("No usable FFmpeg found") },
        { QStringLiteral("m3u8s.ffmpegFilterWindows"), QStringLiteral("FFmpeg (ffmpeg.exe *.exe)") },
        { QStringLiteral("m3u8s.ffmpegFilter"), QStringLiteral("FFmpeg (ffmpeg*)") },
        { QStringLiteral("m3u8s.phase.segmenting"), QStringLiteral("Preparing and segmenting video") },
        { QStringLiteral("m3u8s.phase.probing"), QStringLiteral("Inspecting source video") },
        { QStringLiteral("m3u8s.phase.encrypting"), QStringLiteral("Encrypting and verifying TS segments") },
        { QStringLiteral("m3u8s.phase.archiving"), QStringLiteral("Building the single-file M3U8SP container") },
        { QStringLiteral("m3u8s.phase.finalizing"), QStringLiteral("Publishing media and saving TSSL keys locally") },
        { QStringLiteral("m3u8s.phase.uploading"), QStringLiteral("Uploading packages to WebDAV") },
        { QStringLiteral("m3u8s.phase.canceling"), QStringLiteral("Canceling and cleaning temporary files") },
        { QStringLiteral("m3u8s.phase.parallel"), QStringLiteral("Packaging multiple videos in parallel") },
        { QStringLiteral("m3u8s.processingStatus"), QStringLiteral("Packaging is in progress. The source video will not be modified.") },
        { QStringLiteral("m3u8s.completedStatus"), QStringLiteral("Package completed with %1 encrypted TS segments") },
        { QStringLiteral("m3u8s.failedStatus"), QStringLiteral("Package creation failed") },
        { QStringLiteral("m3u8s.canceledStatus"), QStringLiteral("Package creation canceled") },
        { QStringLiteral("m3u8s.batchProcessingStatus"), QStringLiteral("Packaging %1 of %2: %3") },
        { QStringLiteral("m3u8s.batchParallelProcessingStatus"), QStringLiteral("Completed %1 of %2 packages (%3 active)") },
        { QStringLiteral("m3u8s.batchCompletedStatus"), QStringLiteral("Batch completed: %1 packages with %2 encrypted TS segments") },
        { QStringLiteral("m3u8s.batchPartialStatus"), QStringLiteral("Batch completed: %1 succeeded, %2 failed, %3 encrypted TS segments") },
        { QStringLiteral("m3u8s.batchFailedStatus"), QStringLiteral("Batch completed: all %1 files failed") },
        { QStringLiteral("m3u8s.batchCanceledStatus"), QStringLiteral("Batch canceled after %1 of %2 files finished") },
        { QStringLiteral("m3u8s.batchFileFailure"), QStringLiteral("%1: %2") },
        { QStringLiteral("m3u8s.batchMoreFailures"), QStringLiteral("%1 more failures are available in the application log.") },
        { QStringLiteral("m3u8s.savedTitle"), QStringLiteral("Saved TSSL packages") },
        { QStringLiteral("m3u8s.savedSubtitle"), QStringLiteral("Keys remain on this device and are matched to M3U8S manifests by a 4096-character identifier") },
        { QStringLiteral("m3u8s.noPackages"), QStringLiteral("No TSSL packages saved") },
        { QStringLiteral("m3u8s.noPackagesHint"), QStringLiteral("Create an encrypted video package or import a TSSL backup") },
        { QStringLiteral("m3u8s.identifier"), QStringLiteral("Identifier") },
        { QStringLiteral("m3u8s.identifierLength"), QStringLiteral("%1 characters") },
        { QStringLiteral("m3u8s.segments"), QStringLiteral("%1 TS segments") },
        { QStringLiteral("m3u8s.importTssl"), QStringLiteral("Import TSSL") },
        { QStringLiteral("m3u8s.exportTssl"), QStringLiteral("Export TSSL") },
        { QStringLiteral("m3u8s.batchExportTssl"), QStringLiteral("Batch export TSSL") },
        { QStringLiteral("m3u8s.exportAllTssl"), QStringLiteral("Export all TSSL") },
        { QStringLiteral("m3u8s.batchExportTitle"), QStringLiteral("Export TSSL packages") },
        { QStringLiteral("m3u8s.batchExportPrompt"), QStringLiteral("Choose the valid key packages to export, or export all of them directly.") },
        { QStringLiteral("m3u8s.batchExportSelectedCount"), QStringLiteral("%1 selected") },
        { QStringLiteral("m3u8s.batchExportSelectAll"), QStringLiteral("Select all") },
        { QStringLiteral("m3u8s.batchExportClear"), QStringLiteral("Clear") },
        { QStringLiteral("m3u8s.batchExportSelected"), QStringLiteral("Export selected") },
        { QStringLiteral("m3u8s.batchExportAll"), QStringLiteral("Export all") },
        { QStringLiteral("m3u8s.batchExportDestination"), QStringLiteral("Choose a folder for TSSL backups") },
        { QStringLiteral("m3u8s.batchExportingStatus"), QStringLiteral("Exporting %1 TSSL backups...") },
        { QStringLiteral("m3u8s.batchExportedStatus"), QStringLiteral("Exported %1 TSSL backups") },
        { QStringLiteral("m3u8s.batchExportFailedStatus"), QStringLiteral("Batch TSSL export failed") },
        { QStringLiteral("m3u8s.batchExportEmpty"), QStringLiteral("Select at least one valid TSSL package") },
        { QStringLiteral("m3u8s.allDates"), QStringLiteral("All dates") },
        { QStringLiteral("m3u8s.filterDate"), QStringLiteral("Saved date") },
        { QStringLiteral("m3u8s.loadMore"), QStringLiteral("Load 10 more packages") },
        { QStringLiteral("m3u8s.loading"), QStringLiteral("Loading packages") },
        { QStringLiteral("m3u8s.loadingHint"), QStringLiteral("Only the listed page is decrypted") },
        { QStringLiteral("m3u8s.batchManage"), QStringLiteral("Batch manage") },
        { QStringLiteral("m3u8s.batchDone"), QStringLiteral("Done") },
        { QStringLiteral("m3u8s.batchSelectedCount"), QStringLiteral("%1 selected") },
        { QStringLiteral("m3u8s.batchSelectVisible"), QStringLiteral("Select visible") },
        { QStringLiteral("m3u8s.batchDelete"), QStringLiteral("Delete selected") },
        { QStringLiteral("m3u8s.batchDeleteTitle"), QStringLiteral("Delete TSSL packages") },
        { QStringLiteral("m3u8s.batchDeletePrompt"), QStringLiteral("Permanently delete the %1 selected local TSSL key packages? This cannot be undone.") },
        { QStringLiteral("m3u8s.batchDeletingStatus"), QStringLiteral("Deleting %1 TSSL packages...") },
        { QStringLiteral("m3u8s.batchDeletedStatus"), QStringLiteral("Deleted %1 TSSL packages") },
        { QStringLiteral("m3u8s.batchDeleteFailedStatus"), QStringLiteral("Batch TSSL deletion failed") },
        { QStringLiteral("m3u8s.batchDeleteEmpty"), QStringLiteral("Select at least one TSSL package") },
        { QStringLiteral("m3u8s.noDateResults"), QStringLiteral("No TSSL packages were saved on this date") },
        { QStringLiteral("m3u8s.deleteTssl"), QStringLiteral("Delete TSSL") },
        { QStringLiteral("m3u8s.deleteTitle"), QStringLiteral("Delete local TSSL?") },
        { QStringLiteral("m3u8s.deletePrompt"), QStringLiteral("The encrypted video cannot be decrypted on this device without this key package.") },
        { QStringLiteral("m3u8s.openStorage"), QStringLiteral("Open key storage") },
        { QStringLiteral("m3u8s.openOutput"), QStringLiteral("Open output folder") },
        { QStringLiteral("m3u8s.restoredStatus"), QStringLiteral("TSSL imported into local key storage") },
        { QStringLiteral("m3u8s.exportedStatus"), QStringLiteral("TSSL backup exported") },
        { QStringLiteral("m3u8s.tsslAlreadyExists"), QStringLiteral("This TSSL already exists") },
        { QStringLiteral("m3u8s.deletedStatus"), QStringLiteral("Local TSSL package deleted") },
        { QStringLiteral("m3u8s.invalidPackage"), QStringLiteral("The selected TSSL package is no longer available") },
        { QStringLiteral("m3u8s.invalidSavedPackage"), QStringLiteral("Legacy or invalid TSSL package") },
        { QStringLiteral("m3u8s.chooseVideo"), QStringLiteral("Choose videos to package") },
        { QStringLiteral("m3u8s.chooseOutput"), QStringLiteral("Choose an output folder") },
        { QStringLiteral("m3u8s.chooseFallback"), QStringLiteral("Choose a local fallback folder") },
        { QStringLiteral("m3u8s.chooseTemporary"), QStringLiteral("Choose temporary folder") },
        { QStringLiteral("m3u8s.invalidWebDavOutput"), QStringLiteral("Choose a saved WebDAV service and remote folder") },
        { QStringLiteral("m3u8s.invalidFallback"), QStringLiteral("Choose an available writable local fallback folder") },
        { QStringLiteral("m3u8s.invalidTemporary"), QStringLiteral("Choose an available writable temporary folder") },
        { QStringLiteral("m3u8s.uploadingStatus"), QStringLiteral("Uploading completed packages to WebDAV...") },
        { QStringLiteral("m3u8s.uploadFailedStatus"), QStringLiteral("WebDAV upload failed: %1") },
        { QStringLiteral("m3u8s.uploadPartialStatus"), QStringLiteral("Packaging finished; %1 WebDAV uploads failed and were kept locally") },
        { QStringLiteral("m3u8s.uploadCompletedStatus"), QStringLiteral("Packaging and WebDAV upload completed") },
        { QStringLiteral("m3u8s.invalidOutput"), QStringLiteral("Choose an available writable output folder") },
        { QStringLiteral("m3u8s.openFolderFailed"), QStringLiteral("The folder could not be opened") },
        { QStringLiteral("globalHistory.localIndex"), QStringLiteral("Local index") },
        { QStringLiteral("globalHistory.total"), QStringLiteral("Records") },
        { QStringLiteral("globalHistory.inProgress"), QStringLiteral("In progress") },
        { QStringLiteral("globalHistory.activeDays"), QStringLiteral("Active days") },
        { QStringLiteral("globalHistory.week"), QStringLiteral("Records by last play · 7 days") },
        { QStringLiteral("globalHistory.today"), QStringLiteral("Today") },
        { QStringLiteral("globalHistory.yesterday"), QStringLiteral("Yesterday") },
        { QStringLiteral("globalHistory.remaining"), QStringLiteral("%1 left") },
        { QStringLiteral("history.cleanup"), QStringLiteral("Auto-delete · %1 days") },
        { QStringLiteral("history.cleanupTitle"), QStringLiteral("Auto-delete history") },
        { QStringLiteral("history.keep"), QStringLiteral("Days to keep") },
        { QStringLiteral("history.cleanupHint"), QStringLiteral("Keep 1–3650 calendar days, including today. Older playback records, link history and usage statistics from all sources, including private records, are deleted automatically.") },
        { QStringLiteral("history.cleanupWarning"), QStringLiteral("Saving will permanently delete records older than the new limit.") },
        { QStringLiteral("history.saveDelete"), QStringLiteral("Save and delete") },
        { QStringLiteral("globalHistory.recordCount"), QStringLiteral("%1 of %2 records") },
        { QStringLiteral("globalHistory.recentTitle"), QStringLiteral("Recent playback") },
        { QStringLiteral("globalHistory.recentSubtitle"), QStringLiteral("Each item appears on its most recent playback date") },
        { QStringLiteral("globalHistory.manageByDay"), QStringLiteral("Manage by day") },
        { QStringLiteral("globalHistory.batch"), QStringLiteral("Manage") },
        { QStringLiteral("globalHistory.selectLoaded"), QStringLiteral("Select loaded") },
        { QStringLiteral("globalHistory.selectAll"), QStringLiteral("Select all") },
        { QStringLiteral("globalHistory.clearSelection"), QStringLiteral("Deselect all") },
        { QStringLiteral("globalHistory.selected"), QStringLiteral("%1 selected") },
        { QStringLiteral("globalHistory.removeSelected"), QStringLiteral("Delete selected") },
        { QStringLiteral("globalHistory.cleanInvalid"), QStringLiteral("Clean up invalid records") },
        { QStringLiteral("globalHistory.scan"), QStringLiteral("Checking records…") },
        { QStringLiteral("globalHistory.deleting"), QStringLiteral("Deleting…") },
        { QStringLiteral("globalHistory.review"), QStringLiteral("Review selected records") },
        { QStringLiteral("globalHistory.invalidHint"), QStringLiteral("Checked all pages in this filter for missing files, invalid links and missing services. Hidden services and inaccessible folders are skipped. No network checks.") },
        { QStringLiteral("globalHistory.emptyInvalid"), QStringLiteral("No invalid records found in this filter") },
        { QStringLiteral("globalHistory.deleteHint"), QStringLiteral("Only playback history will be removed. Media files and usage statistics are kept. This cannot be undone.") },
        { QStringLiteral("globalHistory.confirm"), QStringLiteral("Delete (%1)") },
        { QStringLiteral("globalHistory.removed"), QStringLiteral("Deleted %1 records") },
        { QStringLiteral("globalHistory.batchFailed"), QStringLiteral("Could not delete the selected records") },
        { QStringLiteral("globalHistory.managementTitle"), QStringLiteral("Manage playback history by day") },
        { QStringLiteral("globalHistory.managementDate"), QStringLiteral("Playback date") },
        { QStringLiteral("globalHistory.managementEmpty"), QStringLiteral("No playback history on this date") },
        { QStringLiteral("globalHistory.managementDelete"), QStringLiteral("Delete this day's history") },
        { QStringLiteral("globalHistory.managementDeleteTitle"), QStringLiteral("Delete this day's history?") },
        { QStringLiteral("globalHistory.managementDeletePrompt"), QStringLiteral("All playback records for %1 will be permanently deleted.") },
        { QStringLiteral("globalHistory.managementLoadFailed"), QStringLiteral("Playback history for this date could not be loaded") },
        { QStringLiteral("globalHistory.managementDeleteFailed"), QStringLiteral("Playback history for this date could not be deleted") },
        { QStringLiteral("globalHistory.managementInvalidDate"), QStringLiteral("The selected playback date is invalid") },
        { QStringLiteral("globalHistory.filterAll"), QStringLiteral("All") },
        { QStringLiteral("globalHistory.sourceEmby"), QStringLiteral("Emby") },
        { QStringLiteral("globalHistory.sourceJellyfin"), QStringLiteral("Jellyfin") },
        { QStringLiteral("globalHistory.sourceWebDav"), QStringLiteral("WebDAV") },
        { QStringLiteral("globalHistory.sourceIptv"), QStringLiteral("IPTV") },
        { QStringLiteral("globalHistory.sourceLocal"), QStringLiteral("Local") },
        { QStringLiteral("globalHistory.sourceLink"), QStringLiteral("Link") },
        { QStringLiteral("globalHistory.privateIncluded"), QStringLiteral("Private records included") },
        { QStringLiteral("globalHistory.privateBadge"), QStringLiteral("PRIVATE") },
        { QStringLiteral("globalHistory.unavailable"), QStringLiteral("Unavailable") },
        { QStringLiteral("globalHistory.completed"), QStringLiteral("Completed") },
        { QStringLiteral("globalHistory.resumeAt"), QStringLiteral("Resume at %1") },
        { QStringLiteral("globalHistory.started"), QStringLiteral("Started") },
        { QStringLiteral("globalHistory.empty"), QStringLiteral("No playback history yet") },
        { QStringLiteral("globalHistory.emptyHint"), QStringLiteral("Items appear here after playback starts") },
        { QStringLiteral("globalHistory.loading"), QStringLiteral("Loading playback history") },
        { QStringLiteral("globalHistory.loadingHint"), QStringLiteral("Reading the local history index") },
        { QStringLiteral("globalHistory.loadMore"), QStringLiteral("Load more") },
        { QStringLiteral("globalHistory.loadFailed"), QStringLiteral("Playback history could not be loaded") },
        { QStringLiteral("globalHistory.deleteFailed"), QStringLiteral("This history record could not be deleted") },
        { QStringLiteral("globalHistory.invalid"), QStringLiteral("This playback history record is no longer valid") },
        { QStringLiteral("globalHistory.localUnavailable"), QStringLiteral("The local media file is no longer available") },
        { QStringLiteral("globalHistory.linkExpired"), QStringLiteral("The saved playback link is no longer valid") },
        { QStringLiteral("globalHistory.serviceUnavailable"), QStringLiteral("The source service is unavailable or has been removed") },
        { QStringLiteral("globalHistory.channelUnavailable"), QStringLiteral("The IPTV channel is no longer in this playlist") },
        { QStringLiteral("globalHistory.webDavUnavailable"), QStringLiteral("The WebDAV item is no longer available from this service") },
        { QStringLiteral("section.continueWatching"), QStringLiteral("Continue Watching") },
        { QStringLiteral("section.continueSubtitle"), QStringLiteral("Resume progress opens the media details page") },
        { QStringLiteral("section.noProgress"), QStringLiteral("Nothing in progress") },
        { QStringLiteral("section.libraries"), QStringLiteral("Libraries") },
        { QStringLiteral("section.librariesSubtitle"), QStringLiteral("Browse server media categories") },
        { QStringLiteral("search.serverPlaceholder"), QStringLiteral("Search all videos") },
        { QStringLiteral("search.action"), QStringLiteral("Search") },
        { QStringLiteral("search.clear"), QStringLiteral("Clear search") },
        { QStringLiteral("search.results"), QStringLiteral("Search results") },
        { QStringLiteral("search.resultsFor"), QStringLiteral("Results for") },
        { QStringLiteral("search.resultCount"), QStringLiteral("%1 results") },
        { QStringLiteral("search.noResults"), QStringLiteral("No matching videos found") },
        { QStringLiteral("search.noResultsHint"), QStringLiteral("Try a shorter title or a different keyword") },
        { QStringLiteral("search.loading"), QStringLiteral("Searching server") },
        { QStringLiteral("search.loadingHint"), QStringLiteral("Reading matching videos from the current server") },
        { QStringLiteral("loading.home"), QStringLiteral("Loading home") },
        { QStringLiteral("loading.homeHint"), QStringLiteral("Fetching libraries and resume items") },
        { QStringLiteral("loading.library"), QStringLiteral("Loading library") },
        { QStringLiteral("loading.libraryHint"), QStringLiteral("Reading media items from the server") },
        { QStringLiteral("details.noOverview"), QStringLiteral("No overview available.") },
        { QStringLiteral("details.showOverview"), QStringLiteral("Show overview") },
        { QStringLiteral("details.seasonsEpisodes"), QStringLiteral("Seasons & Episodes") },
        { QStringLiteral("details.noSeasons"), QStringLiteral("No seasons available") },
        { QStringLiteral("details.castCrew"), QStringLiteral("Cast & Crew") },
        { "details.mediaInfo", "Media information" },
        { "details.previousStream", "Previous stream" },
        { "details.nextStream", "Next stream" },
        { "stream.title", "Title" },
        { "stream.embedded", "Embedded title" },
        { "stream.range", "Dynamic range" },
        { "stream.profile", "Profile" },
        { "stream.level", "Level" },
        { "stream.aspect", "Aspect ratio" },
        { "stream.interlaced", "Interlaced" },
        { "stream.primaries", "Color primaries" },
        { "stream.space", "Color space" },
        { "stream.transfer", "Color transfer" },
        { "stream.depth", "Bit depth" },
        { "stream.pixel", "Pixel format" },
        { "stream.layout", "Channel layout" },
        { "stream.channels", "Channels" },
        { "stream.sampleRate", "Sample rate" },
        { "stream.external", "External" },
        { "stream.yes", "Yes" },
        { "stream.no", "No" },
        {"details.rating", "Community rating"},
        {"details.director", "Director"},
        {"details.cast", "Starring"},
        {"details.expand", "Read more"},
        {"details.collapse", "Show less"},
        {"details.restart", "Start over"},
        {"details.favorite", "Add to favorites"},
        {"details.unfavorite", "Remove from favorites"},
        {"details.watched", "Mark as watched"},
        {"details.unwatched", "Mark as unwatched"},
        {"details.watchedSeries", "Mark all episodes as watched"},
        {"details.unwatchedSeries", "Mark all episodes as unwatched"},
        {"details.left", "%1 left"},
        {"details.seriesCount", "%1 / %2 episodes watched"},
        {"details.seasonCount", "This season · %1 / %2 watched"},
        { QStringLiteral("details.noCast"), QStringLiteral("No cast information available") },
        { QStringLiteral("player.subtitles"), QStringLiteral("Subtitles") },
        { QStringLiteral("player.loadSubtitle"), QStringLiteral("Load external subtitle") },
        { QStringLiteral("player.selectSubtitleFile"), QStringLiteral("Select subtitle file") },
        { QStringLiteral("player.subtitleFiles"), QStringLiteral("Subtitle files") },
        { QStringLiteral("player.allFiles"), QStringLiteral("All files") },
        { QStringLiteral("player.noSubtitles"), QStringLiteral("No subtitles") },
        { QStringLiteral("player.subtitleOff"), QStringLiteral("Off") },
        { QStringLiteral("player.audio"), QStringLiteral("Audio") },
        { QStringLiteral("player.tracks"), QStringLiteral("tracks") },
        { QStringLiteral("player.noAudioTracks"), QStringLiteral("No audio tracks") },
        { QStringLiteral("player.speed"), QStringLiteral("Speed") },
        { QStringLiteral("player.current"), QStringLiteral("Current") },
        { QStringLiteral("player.currentSpeed"), QStringLiteral("Current speed") },
        { QStringLiteral("player.volume"), QStringLiteral("Volume") },
        { QStringLiteral("player.loading"), QStringLiteral("Loading video") },
        { QStringLiteral("player.buffering"), QStringLiteral("Buffering") },
        { QStringLiteral("player.seeking"), QStringLiteral("Seeking") },
        { QStringLiteral("player.networkHint"), QStringLiteral("Waiting for the stream") },
        { QStringLiteral("player.info"), QStringLiteral("Info") },
        { QStringLiteral("player.videoInfo"), QStringLiteral("Video Info") },
        { QStringLiteral("player.resolution"), QStringLiteral("Resolution") },
        { QStringLiteral("player.codec"), QStringLiteral("Codec") },
        { QStringLiteral("player.sourceFrameRate"), QStringLiteral("Source frame rate") },
        { QStringLiteral("player.frameRate"), QStringLiteral("Frame rate") },
        { QStringLiteral("player.networkSpeed"), QStringLiteral("Network speed") },
        { QStringLiteral("player.networkSpeedShort"), QStringLiteral("NET") },
        { QStringLiteral("player.bitrate"), QStringLiteral("Bitrate") },
        { QStringLiteral("player.cacheDuration"), QStringLiteral("Cached") },
        { QStringLiteral("player.cacheShort"), QStringLiteral("Cache") },
        { QStringLiteral("player.infoHint"), QStringLiteral("Detected from mpv playback and cache state") },
        { QStringLiteral("player.settings"), QStringLiteral("Settings") },
        { QStringLiteral("player.settingsTitle"), QStringLiteral("Player Settings") },
        { QStringLiteral("player.settingsHint"), QStringLiteral("Playback, subtitles, and HUD telemetry") },
        { QStringLiteral("player.hudMetricsSection"), QStringLiteral("Top-right HUD Display") },
        { QStringLiteral("player.hudMetricsHint"), QStringLiteral("Choose live indicators shown at top-right") },
        { QStringLiteral("player.hudMetricFps"), QStringLiteral("FPS") },
        { QStringLiteral("player.hudMetricNetwork"), QStringLiteral("Network") },
        { QStringLiteral("player.hudMetricCpu"), QStringLiteral("CPU") },
        { QStringLiteral("player.hudMetricGpu"), QStringLiteral("GPU") },
        { QStringLiteral("player.hudMetricCache"), QStringLiteral("Cached") },
        { QStringLiteral("player.hudMetricBitrate"), QStringLiteral("Bitrate") },
        { QStringLiteral("player.hudMetricClock"), QStringLiteral("Clock") },
        { QStringLiteral("player.hudMetricsReset"), QStringLiteral("Reset") },
        { QStringLiteral("player.hudAlwaysVisible"), QStringLiteral("Always show top-right stats") },
        { QStringLiteral("player.hudAlwaysVisibleHint"), QStringLiteral("Keep visible after controls auto-hide") },
        { QStringLiteral("player.lockControls"), QStringLiteral("Lock controls") },
        { QStringLiteral("player.unlockControls"), QStringLiteral("Unlock controls") },
        { QStringLiteral("player.playbackSection"), QStringLiteral("Video & Playback") },
        { QStringLiteral("player.aspectMode"), QStringLiteral("Aspect / Fill") },
        { QStringLiteral("player.aspectFit"), QStringLiteral("Fit") },
        { QStringLiteral("player.aspectFill"), QStringLiteral("Fill") },
        { QStringLiteral("player.hardwareDecoding"), QStringLiteral("Hardware decoding") },
        { QStringLiteral("player.smoothInterpolation"), QStringLiteral("Smooth interpolation") },
        { QStringLiteral("player.loopFile"), QStringLiteral("Loop video") },
        { QStringLiteral("player.syncSection"), QStringLiteral("Subtitles & Audio Sync") },
        { QStringLiteral("player.subtitleScale"), QStringLiteral("Subtitle size") },
        { QStringLiteral("player.subtitleDelay"), QStringLiteral("Subtitle delay") },
        { QStringLiteral("player.audioDelay"), QStringLiteral("Audio delay") },
        { QStringLiteral("player.interfaceSection"), QStringLiteral("Controls & Renderer") },
        { QStringLiteral("player.showRemainingTime"), QStringLiteral("Show remaining time") },
        { QStringLiteral("player.nextPlaybackHint"), QStringLiteral("Applies on next playback") },
        { QStringLiteral("player.cpuUsage"), QStringLiteral("CPU usage") },
        { QStringLiteral("player.gpuUsage"), QStringLiteral("GPU usage") },
        { QStringLiteral("settings.title"), QStringLiteral("Settings") },
        { QStringLiteral("settings.subtitle"), QStringLiteral("Appearance, language, and desktop behavior") },
        { QStringLiteral("settings.category.general"), QStringLiteral("General") },
        { QStringLiteral("settings.appearance"), QStringLiteral("Appearance") },
        { QStringLiteral("settings.theme"), QStringLiteral("Theme") },
        { QStringLiteral("settings.language"), QStringLiteral("Language") },
        { QStringLiteral("settings.embyHomeLayout"), QStringLiteral("Emby home layout") },
        { QStringLiteral("settings.jellyfinHomeLayout"), QStringLiteral("Jellyfin home layout") },
        { QStringLiteral("settings.playerLayout"), QStringLiteral("Player layout") },
        { QStringLiteral("settings.videoOutputBackend"), QStringLiteral("Video output backend") },
        { QStringLiteral("option.videoOutputAuto"), QStringLiteral("Automatic (measured on this PC)") },
        { QStringLiteral("option.videoOutputVulkan"), QStringLiteral("Prefer Vulkan") },
        { QStringLiteral("player.videoOutputSwitched"), QStringLiteral("Frames kept dropping, so playback switched to %1 and continued from the current position.") },
        { QStringLiteral("player.videoOutputRestored"), QStringLiteral("The other renderer was not smoother. Playback is back on %1.") },
        { QStringLiteral("settings.serviceCardSize"), QStringLiteral("Service card size") },
        { QStringLiteral("settings.pageTransitions"), QStringLiteral("Page transition animations") },
        { QStringLiteral("settings.interfaceFont"), QStringLiteral("Interface font") },
        { QStringLiteral("option.systemFont"), QStringLiteral("System default") },
        { QStringLiteral("settings.recommendations"), QStringLiteral("Emby recommendations") },
        { QStringLiteral("settings.embyRecommendationRefresh"), QStringLiteral("Recommendation updates") },
        { QStringLiteral("settings.embyRecommendationFilter"), QStringLiteral("Excluded series genres") },
        { QStringLiteral("settings.updates"), QStringLiteral("Updates") },
        { QStringLiteral("updates.currentVersion"), QStringLiteral("Current version") },
        { QStringLiteral("updates.channel"), QStringLiteral("Update channel") },
        { QStringLiteral("updates.stable"), QStringLiteral("Stable") },
        { QStringLiteral("updates.beta"), QStringLiteral("Beta") },
        { QStringLiteral("updates.alpha"), QStringLiteral("Alpha") },
        { QStringLiteral("updates.automatic"), QStringLiteral("Check automatically once per day") },
        { QStringLiteral("updates.status"), QStringLiteral("Check status") },
        { QStringLiteral("updates.notChecked"), QStringLiteral("Not checked yet") },
        { QStringLiteral("updates.check"), QStringLiteral("Check now") },
        { QStringLiteral("updates.checking"), QStringLiteral("Checking...") },
        { QStringLiteral("updates.cancel"), QStringLiteral("Cancel") },
        { QStringLiteral("updates.latest"), QStringLiteral("Available update") },
        { QStringLiteral("recommendations.dailyRefresh"), QStringLiteral("Automatically refreshed once per day") },
        { QStringLiteral("recommendations.manualRefresh"), QStringLiteral("Refresh now") },
        { QStringLiteral("recommendations.refreshing"), QStringLiteral("Refreshing recommendations...") },
        { QStringLiteral("recommendations.refreshQueued"), QStringLiteral("Will refresh when you next open an Emby service") },
        { QStringLiteral("recommendations.refreshFailed"), QStringLiteral("Refresh failed; existing recommendations were kept") },
        { QStringLiteral("recommendations.lastUpdated"), QStringLiteral("Last updated %1") },
        { QStringLiteral("recommendations.genreLoading"), QStringLiteral("Loading series genres...") },
        { QStringLiteral("recommendations.genreUnavailable"), QStringLiteral("Open an Emby service once to load available genres") },
        { QStringLiteral("settings.desktop"), QStringLiteral("Desktop") },
        { QStringLiteral("settings.history"), QStringLiteral("Playback history") },
        { QStringLiteral("settings.historyRetention"), QStringLiteral("Keep playback history for") },
        { QStringLiteral("settings.webdav"), QStringLiteral("WebDAV") },
        { QStringLiteral("settings.tsslBackup"), QStringLiteral("TSSL backup") },
        { QStringLiteral("tsslBackup.format"), QStringLiteral("Backup format") },
        { QStringLiteral("tsslBackup.formatZip"), QStringLiteral("ZIP archive (recommended)") },
        { QStringLiteral("tsslBackup.formatFiles"), QStringLiteral("Independent TSSL files (legacy)") },
        { QStringLiteral("tsslBackup.target"), QStringLiteral("Backup target") },
        { QStringLiteral("tsslBackup.none"), QStringLiteral("Not configured") },
        { QStringLiteral("tsslBackup.local"), QStringLiteral("Local folder") },
        { QStringLiteral("tsslBackup.webdav"), QStringLiteral("WebDAV") },
        { QStringLiteral("tsslBackup.s3"), QStringLiteral("S3") },
        { QStringLiteral("tsslBackup.localPath"), QStringLiteral("Local backup folder") },
        { QStringLiteral("tsslBackup.choosePath"), QStringLiteral("Choose folder") },
        { QStringLiteral("tsslBackup.webDavService"), QStringLiteral("WebDAV service") },
        { QStringLiteral("tsslBackup.remotePath"), QStringLiteral("Remote folder") },
        { QStringLiteral("tsslBackup.endpoint"), QStringLiteral("S3 endpoint") },
        { QStringLiteral("tsslBackup.bucket"), QStringLiteral("S3 bucket") },
        { QStringLiteral("tsslBackup.region"), QStringLiteral("S3 region") },
        { QStringLiteral("tsslBackup.prefix"), QStringLiteral("Object prefix") },
        { QStringLiteral("tsslBackup.accessKey"), QStringLiteral("Access key") },
        { QStringLiteral("tsslBackup.secret"), QStringLiteral("Secret key") },
        { QStringLiteral("tsslBackup.secretConfigured"), QStringLiteral("Secret key saved") },
        { QStringLiteral("tsslBackup.secretPlaceholder"), QStringLiteral("Enter a secret key") },
        { QStringLiteral("tsslBackup.saveSecret"), QStringLiteral("Save secret") },
        { QStringLiteral("tsslBackup.backup"), QStringLiteral("Back up TSSL now") },
        { QStringLiteral("tsslBackup.restore"), QStringLiteral("Restore backup") },
        { QStringLiteral("tsslBackup.cancel"), QStringLiteral("Cancel") },
        { QStringLiteral("tsslBackup.inProgress"), QStringLiteral("Working...") },
        { QStringLiteral("tsslBackup.statusPreparing"), QStringLiteral("Preparing %1 TSSL packages...") },
        { QStringLiteral("tsslBackup.statusScanning"), QStringLiteral("Checking TSSL packages for backup...") },
        { QStringLiteral("tsslBackup.statusProgress"), QStringLiteral("Uploading %1/%2 backup files...") },
        { QStringLiteral("tsslBackup.statusCompressing"), QStringLiteral("Compressing %1/%2 TSSL packages...") },
        { QStringLiteral("tsslBackup.statusExtracting"), QStringLiteral("Extracting and validating %1/%2 TSSL packages...") },
        { QStringLiteral("tsslBackup.statusImporting"), QStringLiteral("Importing %1/%2 TSSL packages...") },
        { QStringLiteral("tsslBackup.statusCopyProgress"), QStringLiteral("Saving %1/%2 backup files to the local folder...") },
        { QStringLiteral("tsslBackup.statusLocalPreparing"), QStringLiteral("Finding TSSL backups in the local folder...") },
        { QStringLiteral("tsslBackup.statusDone"), QStringLiteral("Backed up %1 TSSL packages") },
        { QStringLiteral("tsslBackup.statusLocalDone"), QStringLiteral("Backed up %1 TSSL packages to the local folder") },
        { QStringLiteral("tsslBackup.statusCopying"), QStringLiteral("Copying %1 TSSL packages to the local folder...") },
        { QStringLiteral("tsslBackup.statusRestoring"), QStringLiteral("Processing %1 backup files for restore...") },
        { QStringLiteral("tsslBackup.statusRemotePreparing"), QStringLiteral("Finding TSSL backups on the remote target...") },
        { QStringLiteral("tsslBackup.statusDownloading"), QStringLiteral("Downloading %1/%2 TSSL backups...") },
        { QStringLiteral("tsslBackup.statusRestoreCanceled"), QStringLiteral("TSSL restore canceled") },
        { QStringLiteral("tsslBackup.statusCanceled"), QStringLiteral("TSSL backup canceled") },
        { QStringLiteral("tsslBackup.statusRestoreDone"), QStringLiteral("Restored %1 TSSL packages (%2 already existed, %3 failed)") },
        { QStringLiteral("tsslBackup.noLocalPath"), QStringLiteral("Choose a local backup folder first") },
        { QStringLiteral("tsslBackup.invalidLocalPath"), QStringLiteral("The local backup folder is unavailable or not writable") },
        { QStringLiteral("tsslBackup.noBackupFiles"), QStringLiteral("No TSSL backups were found in the local folder") },
        { QStringLiteral("tsslBackup.noRemoteFiles"), QStringLiteral("No TSSL backups were found on the remote target") },
        { QStringLiteral("tsslBackup.statusFailed"), QStringLiteral("TSSL backup failed") },
        { QStringLiteral("tsslBackup.statusCanceling"), QStringLiteral("Canceling the TSSL operation...") },
        { QStringLiteral("tsslBackup.noTarget"), QStringLiteral("Choose a backup target first") },
        { QStringLiteral("tsslBackup.noWebDavService"), QStringLiteral("Select an available WebDAV service") },
        { QStringLiteral("tsslBackup.webDavPasswordRequired"), QStringLiteral("Save the WebDAV password before backing up") },
        { QStringLiteral("tsslBackup.s3SecretRequired"), QStringLiteral("Save the S3 secret key before backing up") },
        { QStringLiteral("tsslBackup.noPackages"), QStringLiteral("No valid TSSL packages to back up") },
        { QStringLiteral("settings.privacy"), QStringLiteral("Privacy") },
        { QStringLiteral("settings.privacyPin"), QStringLiteral("Privacy PIN") },
        { QStringLiteral("settings.minimizeToTray"), QStringLiteral("Minimize to tray") },
        { QStringLiteral("history.title"), QStringLiteral("History Stats") },
        { QStringLiteral("history.subtitle"), QStringLiteral("Viewing time and network usage from the last %1 days") },
        { QStringLiteral("history.allStates"), QStringLiteral("All statuses") },
        { QStringLiteral("history.noProgress"), QStringLiteral("No progress") },
        { QStringLiteral("history.allDates"), QStringLiteral("All dates") },
        { QStringLiteral("history.daysRange"), QStringLiteral("Last %1 days") },
        { QStringLiteral("history.custom"), QStringLiteral("Custom dates") },
        { QStringLiteral("history.dateError"), QStringLiteral("Enter valid dates in order, ending no later than today.") },
        { QStringLiteral("history.from"), QStringLiteral("Start date") },
        { QStringLiteral("history.through"), QStringLiteral("End date") },
        { QStringLiteral("history.apply"), QStringLiteral("Apply") },
        { QStringLiteral("history.reset"), QStringLiteral("Clear filters") },
        { QStringLiteral("history.noMatches"), QStringLiteral("No matching records") },
        { QStringLiteral("history.heat"), QStringLiteral("Viewing calendar") },
        { QStringLiteral("history.share"), QStringLiteral("Watch time by source") },
        { QStringLiteral("history.timeOfDay"), QStringLiteral("Watch time by hour") },
        { QStringLiteral("history.compare"), QStringLiteral("Last 7 days vs. prior 7") },
        { QStringLiteral("history.untracked"), QStringLiteral("Hourly tracking starts with this update") },
        { QStringLiteral("history.insufficient"), QStringLiteral("Keep at least 14 days for a full comparison") },
        { QStringLiteral("history.new"), QStringLiteral("New") },
        { QStringLiteral("history.noWatch"), QStringLiteral("No watch time yet") },
        { QStringLiteral("history.weekdays"), QStringLiteral("Sun,Mon,Tue,Wed,Thu,Fri,Sat") },
        { QStringLiteral("history.months"), QStringLiteral("Jan,Feb,Mar,Apr,May,Jun,Jul,Aug,Sep,Oct,Nov,Dec") },
        { QStringLiteral("history.calendarActive"), QStringLiteral("%1 active days") },
        { QStringLiteral("history.dayPeak"), QStringLiteral("Longest day") },
        { QStringLiteral("history.monthTitle"), QStringLiteral("Your %1 in review") },
        { QStringLiteral("history.monthLabel"), QStringLiteral("Watch time this month") },
        { QStringLiteral("history.monthChange"), QStringLiteral("%1 vs. last month to date") },
        { QStringLiteral("history.monthPartial"), QStringLiteral("Retained since %1") },
        { QStringLiteral("history.monthDates"), QStringLiteral("%1 – %2") },
        { QStringLiteral("history.streak"), QStringLiteral("Current streak") },
        { QStringLiteral("history.dayCount"), QStringLiteral("%1 days") },
        { QStringLiteral("history.oneDay"), QStringLiteral("1 day") },
        { QStringLiteral("history.recentDays"), QStringLiteral("%1 days") },
        { QStringLiteral("history.viewDay"), QStringLiteral("View playback records") },
        { QStringLiteral("history.rangeSummary"), QStringLiteral("Period summary") },
        { QStringLiteral("history.backRange"), QStringLiteral("Back to summary") },
        { QStringLiteral("history.selectDay"), QStringLiteral("Select a square for daily details") },
        { QStringLiteral("history.noDay"), QStringLiteral("No watch time on this day") },
        { QStringLiteral("history.expiredDay"), QStringLiteral("No records retained for this date") },
        { QStringLiteral("history.notRetained"), QStringLiteral("Outside retention") },
        { QStringLiteral("history.calendarLegend"), QStringLiteral("No viewing,Under 30 min,30–59 min,1–2 h,2 h or more") },
        { QStringLiteral("history.less"), QStringLiteral("Less") },
        { QStringLiteral("history.more"), QStringLiteral("More") },
        { QStringLiteral("history.traffic"), QStringLiteral("Traffic") },
        { QStringLiteral("history.delta"), QStringLiteral("Change") },
        { QStringLiteral("history.hourNote"), QStringLiteral("Local time · %1 tracked") },
        { QStringLiteral("history.periodRange"), QStringLiteral("%1 – %2") },
        { QStringLiteral("history.totalWatch"), QStringLiteral("Total watch time") },
        { QStringLiteral("history.watchWeek"), QStringLiteral("Watch time · 7 days") },
        { QStringLiteral("history.watchAverage"), QStringLiteral("Per active day") },
        { QStringLiteral("history.totalTraffic"), QStringLiteral("Total traffic") },
        { QStringLiteral("history.dailyRecords"), QStringLiteral("Daily records") },
        { QStringLiteral("history.empty"), QStringLiteral("No playback history yet") },
        { QStringLiteral("history.service"), QStringLiteral("Service") },
        { QStringLiteral("history.watch"), QStringLiteral("Watch time") },
        { QStringLiteral("history.traffic"), QStringLiteral("Traffic") },
        { QStringLiteral("history.normalTraffic"), QStringLiteral("Normal traffic") },
        { QStringLiteral("history.keepAliveTraffic"), QStringLiteral("Keep-alive traffic") },
        { QStringLiteral("history.download"), QStringLiteral("Download") },
        { QStringLiteral("history.upload"), QStringLiteral("Upload") },
        { QStringLiteral("history.totalDownload"), QStringLiteral("Total download") },
        { QStringLiteral("history.totalUpload"), QStringLiteral("Total upload") },
        { QStringLiteral("history.retention"), QStringLiteral("Records are kept for %1 days and old records are removed automatically.") },
        { QStringLiteral("history.days"), QStringLiteral("days") },
        { QStringLiteral("history.privateBadge"), QStringLiteral("Private") },
        { QStringLiteral("history.subtitlePrivacy"), QStringLiteral("Privacy mode includes private records from the last %1 days") },
        { QStringLiteral("privacy.editCards"), QStringLiteral("Privacy Cards") },
        { QStringLiteral("privacy.noCards"), QStringLiteral("No private service cards") },
        { QStringLiteral("privacy.pinTitle"), QStringLiteral("Enter privacy PIN") },
        { QStringLiteral("privacy.pinPlaceholder"), QStringLiteral("PIN") },
        { QStringLiteral("privacy.oldPin"), QStringLiteral("Old PIN") },
        { QStringLiteral("privacy.newPin"), QStringLiteral("New PIN") },
        { QStringLiteral("privacy.confirmPin"), QStringLiteral("Confirm PIN") },
        { QStringLiteral("privacy.pinConfigured"), QStringLiteral("PIN configured") },
        { QStringLiteral("privacy.pinMissing"), QStringLiteral("Set a PIN before entering privacy mode") },
        { QStringLiteral("privacy.setPin"), QStringLiteral("Set PIN") },
        { QStringLiteral("privacy.changePin"), QStringLiteral("Change PIN") },
        { QStringLiteral("privacy.editorTitle"), QStringLiteral("Privacy card editor") },
        { QStringLiteral("privacy.editorHint"), QStringLiteral("Select service cards that should only appear in privacy mode.") },
        { QStringLiteral("privacy.pinMismatch"), QStringLiteral("The new PIN entries do not match") },
        { QStringLiteral("privacy.pinInvalid"), QStringLiteral("PIN must be 4 to 12 digits") },
        { QStringLiteral("privacy.pinWrong"), QStringLiteral("Incorrect PIN") },
        { QStringLiteral("privacy.pinSaved"), QStringLiteral("Privacy PIN updated") },
        { QStringLiteral("privacy.entered"), QStringLiteral("Privacy mode enabled") },
        { QStringLiteral("privacy.exited"), QStringLiteral("Privacy mode disabled") },
        { QStringLiteral("option.system"), QStringLiteral("Follow system") },
        { QStringLiteral("option.dark"), QStringLiteral("Dark") },
        { QStringLiteral("option.light"), QStringLiteral("Light") },
        { QStringLiteral("option.zh"), QStringLiteral("简体中文") },
        { QStringLiteral("option.en"), QStringLiteral("English") },
        { QStringLiteral("option.homeTrendy"), QStringLiteral("Trendy") },
        { QStringLiteral("option.homeTraditional"), QStringLiteral("Traditional") },
        { QStringLiteral("option.playerTrendy"), QStringLiteral("Modern") },
        { QStringLiteral("option.playerTraditional"), QStringLiteral("Classic") },
        { QStringLiteral("nav.scheduledTasks"), QStringLiteral("Keep-Alive Tasks") },
        { QStringLiteral("schedule.subtitle"), QStringLiteral("Create manual or recurring silent background playback strategies for Emby") },
        { QStringLiteral("schedule.add"), QStringLiteral("New Strategy") },
        { QStringLiteral("schedule.edit"), QStringLiteral("Edit Strategy") },
        { QStringLiteral("schedule.source"), QStringLiteral("Emby source") },
        { QStringLiteral("schedule.duration"), QStringLiteral("Playback duration") },
        { QStringLiteral("schedule.minutes"), QStringLiteral("minutes") },
        { QStringLiteral("schedule.type"), QStringLiteral("Run strategy") },
        { QStringLiteral("schedule.typeManual"), QStringLiteral("Manual only") },
        { QStringLiteral("schedule.typeDaily"), QStringLiteral("Every day") },
        { QStringLiteral("schedule.typeWeekly"), QStringLiteral("Every week") },
        { QStringLiteral("schedule.typeMonthly"), QStringLiteral("Every month") },
        { QStringLiteral("schedule.typeCustomMonthly"), QStringLiteral("Custom monthly dates") },
        { QStringLiteral("schedule.startTime"), QStringLiteral("Start time") },
        { QStringLiteral("schedule.weekday"), QStringLiteral("Day of week") },
        { QStringLiteral("schedule.monthDay"), QStringLiteral("Day of month") },
        { QStringLiteral("schedule.customDays"), QStringLiteral("Monthly dates") },
        { QStringLiteral("schedule.enabled"), QStringLiteral("Automatic scheduling") },
        { QStringLiteral("schedule.enabledBadge"), QStringLiteral("Enabled") },
        { QStringLiteral("schedule.disabledBadge"), QStringLiteral("Paused") },
        { QStringLiteral("schedule.save"), QStringLiteral("Save Strategy") },
        { QStringLiteral("schedule.saveAndRun"), QStringLiteral("Save & Start Now") },
        { QStringLiteral("schedule.runNow"), QStringLiteral("Start Now") },
        { QStringLiteral("schedule.manualHint"), QStringLiteral("Save the strategy for manual starts, or save and start it immediately.") },
        { QStringLiteral("schedule.scheduledHint"), QStringLiteral("Automatic runs use the computer's local time. Foreground playback always takes priority.") },
        { QStringLiteral("schedule.empty"), QStringLiteral("No saved keep-alive strategies") },
        { QStringLiteral("schedule.noSources"), QStringLiteral("Add and sign in to an Emby source first") },
        { QStringLiteral("schedule.statusIdle"), QStringLiteral("Ready to start") },
        { QStringLiteral("schedule.statusWaiting"), QStringLiteral("Waiting for foreground playback to finish") },
        { QStringLiteral("schedule.statusStarting"), QStringLiteral("Preparing background playback") },
        { QStringLiteral("schedule.statusPlaying"), QStringLiteral("Playing in background") },
        { QStringLiteral("schedule.statusCompleted"), QStringLiteral("Playback duration completed") },
        { QStringLiteral("schedule.statusError"), QStringLiteral("Task failed") },
        { QStringLiteral("schedule.progress"), QStringLiteral("Progress") },
        { QStringLiteral("schedule.manual"), QStringLiteral("Manual start") },
        { QStringLiteral("schedule.savedConfigs"), QStringLiteral("saved configurations") },
        { QStringLiteral("schedule.deleteTitle"), QStringLiteral("Delete playback configuration") },
        { QStringLiteral("schedule.deletePrompt"), QStringLiteral("Delete this background playback configuration?") },
        { QStringLiteral("schedule.errorSource"), QStringLiteral("Select an Emby source with a saved session") },
        { QStringLiteral("schedule.errorBusy"), QStringLiteral("Another background playback task is already active") },
        { QStringLiteral("schedule.errorCustomDays"), QStringLiteral("Select at least one monthly date") },
        { QStringLiteral("schedule.missedTitle"), QStringLiteral("Missed keep-alive tasks") },
        { QStringLiteral("schedule.missedIgnore"), QStringLiteral("Skip These Runs") },
        { QStringLiteral("schedule.missedRun"), QStringLiteral("Run Now") },
        { QStringLiteral("schedule.weekday1"), QStringLiteral("Monday") },
        { QStringLiteral("schedule.weekday2"), QStringLiteral("Tuesday") },
        { QStringLiteral("schedule.weekday3"), QStringLiteral("Wednesday") },
        { QStringLiteral("schedule.weekday4"), QStringLiteral("Thursday") },
        { QStringLiteral("schedule.weekday5"), QStringLiteral("Friday") },
        { QStringLiteral("schedule.weekday6"), QStringLiteral("Saturday") },
        { QStringLiteral("schedule.weekday7"), QStringLiteral("Sunday") },
    };
    return texts;
}

const QHash<QString, QString>& chineseTexts()
{
    static const QHash<QString, QString> texts {
        { QStringLiteral("dialog.errorTitle"), QStringLiteral("错误") },
        { QStringLiteral("dialog.errorSummary"), QStringLiteral("操作未完成") },
        { QStringLiteral("dialog.errorHint"), QStringLiteral("请查看下面的详细信息，然后重试。") },
        { QStringLiteral("error.genericSummary"), QStringLiteral("操作无法完成") },
        { QStringLiteral("error.genericHint"), QStringLiteral("请检查相关信息后重试；如果问题持续存在，可复制技术详情用于反馈。") },
        { QStringLiteral("error.genericTitle"), QStringLiteral("操作失败") },
        { QStringLiteral("error.validationTitle"), QStringLiteral("请检查输入信息") },
        { QStringLiteral("error.networkTitle"), QStringLiteral("连接出现问题") },
        { QStringLiteral("error.authenticationTitle"), QStringLiteral("登录验证失败") },
        { QStringLiteral("error.fileTitle"), QStringLiteral("文件访问失败") },
        { QStringLiteral("error.playbackTitle"), QStringLiteral("播放出现问题") },
        { QStringLiteral("error.packagingTitle"), QStringLiteral("视频打包失败") },
        { QStringLiteral("error.validationSummary"), QStringLiteral("部分信息需要检查") },
        { QStringLiteral("error.validationHint"), QStringLiteral("请检查已选内容和必填项，然后重试。") },
        { QStringLiteral("error.networkSummary"), QStringLiteral("网络请求未能完成") },
        { QStringLiteral("error.networkHint"), QStringLiteral("请检查服务器地址和网络连接，然后重试。") },
        { QStringLiteral("error.authenticationSummary"), QStringLiteral("服务器未接受当前凭据") },
        { QStringLiteral("error.authenticationHint"), QStringLiteral("请检查用户名、密码和服务器权限。") },
        { QStringLiteral("error.fileSummary"), QStringLiteral("文件或文件夹无法使用") },
        { QStringLiteral("error.fileHint"), QStringLiteral("请确认路径存在，并确保应用具有访问权限。") },
        { QStringLiteral("error.playbackSummary"), QStringLiteral("此媒体无法播放") },
        { QStringLiteral("error.playbackHint"), QStringLiteral("请尝试其他来源，或检查媒体是否可用且格式受支持。") },
        { QStringLiteral("error.packagingSummary"), QStringLiteral("视频无法打包") },
        { QStringLiteral("error.packagingHint"), QStringLiteral("MPEG-TS 打包需要使用 H.264 或 H.265 编码；请不要直接复制不兼容的视频流。") },
        { QStringLiteral("error.details"), QStringLiteral("技术详情") },
        { QStringLiteral("error.copyDetails"), QStringLiteral("复制详情") },
        { QStringLiteral("error.detailsCopied"), QStringLiteral("已复制") },
        { QStringLiteral("dialog.overviewTitle"), QStringLiteral("简介") },
        { QStringLiteral("details.showOverview"), QStringLiteral("显示简介") },
        { QStringLiteral("app.title"), QStringLiteral("Vesper") },
        { QStringLiteral("tray.show"), QStringLiteral("显示 Vesper") },
        { QStringLiteral("tray.hide"), QStringLiteral("隐藏 Vesper") },
        { QStringLiteral("tray.quit"), QStringLiteral("退出 Vesper") },
        { QStringLiteral("tray.paused"), QStringLiteral("已暂停") },
        { QStringLiteral("tray.backward"), QStringLiteral("后退 15 秒") },
        { QStringLiteral("tray.forward"), QStringLiteral("快进 15 秒") },
        { QStringLiteral("window.minimize"), QStringLiteral("最小化") },
        { QStringLiteral("window.maximize"), QStringLiteral("最大化") },
        { QStringLiteral("window.restore"), QStringLiteral("还原") },
        { QStringLiteral("window.close"), QStringLiteral("关闭") },
        { QStringLiteral("nav.services"), QStringLiteral("服务") },
        { QStringLiteral("music.newest"), QStringLiteral("现在就听") },
        { QStringLiteral("music.albums"), QStringLiteral("专辑") },
        { QStringLiteral("music.artists"), QStringLiteral("艺术家") },
        { QStringLiteral("music.frequent"), QStringLiteral("常听专辑") },
        { QStringLiteral("music.favorites"), QStringLiteral("我的收藏") },
        { QStringLiteral("music.playlists"), QStringLiteral("播放列表") },
        { QStringLiteral("music.search"), QStringLiteral("搜索结果") },
        { QStringLiteral("music.library"), QStringLiteral("资料库") },
        { QStringLiteral("music.find"), QStringLiteral("搜索艺术家、专辑、歌曲") },
        { QStringLiteral("music.album"), QStringLiteral("专辑") },
        { QStringLiteral("music.artist"), QStringLiteral("艺术家") },
        { QStringLiteral("music.playlist"), QStringLiteral("播放列表") },
        { QStringLiteral("music.newPlaylist"), QStringLiteral("新建播放列表") },
        { QStringLiteral("music.addPlaylist"), QStringLiteral("添加到播放列表") },
        { QStringLiteral("music.editPlaylist"), QStringLiteral("编辑播放列表") },
        { QStringLiteral("music.deletePlaylist"), QStringLiteral("删除播放列表") },
        { QStringLiteral("music.removeSong"), QStringLiteral("从播放列表移除") },
        { QStringLiteral("music.deletePrompt"), QStringLiteral("删除“%1”？资料库中的歌曲会保留。") },
        { QStringLiteral("music.removePrompt"), QStringLiteral("将“%1”从此播放列表移除？") },
        { QStringLiteral("music.playlistName"), QStringLiteral("播放列表名称") },
        { QStringLiteral("music.comment"), QStringLiteral("描述") },
        { QStringLiteral("music.public"), QStringLiteral("公开播放列表") },
        { QStringLiteral("music.readOnly"), QStringLiteral("只读") },
        { QStringLiteral("music.findPlaylist"), QStringLiteral("搜索播放列表") },
        { QStringLiteral("music.selectSongs"), QStringLiteral("多选") },
        { QStringLiteral("music.addAlbum"), QStringLiteral("将整张专辑添加到播放列表") },
        { QStringLiteral("music.create"), QStringLiteral("创建") },
        { QStringLiteral("music.created"), QStringLiteral("已创建播放列表") },
        { QStringLiteral("music.added"), QStringLiteral("已添加到播放列表") },
        { QStringLiteral("music.saved"), QStringLiteral("已更新播放列表") },
        { QStringLiteral("music.removed"), QStringLiteral("已从播放列表移除歌曲") },
        { QStringLiteral("music.deleted"), QStringLiteral("已删除播放列表") },
        { QStringLiteral("music.listChanged"), QStringLiteral("播放列表已变更，未移除歌曲。") },
        { QStringLiteral("music.forbidden"), QStringLiteral("当前账号无权执行此操作。") },
        { QStringLiteral("music.notFound"), QStringLiteral("未找到该项目，请刷新后重试。") },
        { QStringLiteral("music.tooManySongs"), QStringLiteral("每次最多选择 50,000 首歌曲。") },
        { QStringLiteral("music.song"), QStringLiteral("歌曲") },
        { QStringLiteral("music.recent"), QStringLiteral("最近添加") },
        { QStringLiteral("music.featured"), QStringLiteral("新入库专辑") },
        { QStringLiteral("music.shuffle"), QStringLiteral("随机播放") },
        { QStringLiteral("music.tracks"), QStringLiteral("歌曲") },
        { QStringLiteral("music.trackCount"), QStringLiteral("%1 首歌曲") },
        { QStringLiteral("music.queue"), QStringLiteral("播放队列") },
        { QStringLiteral("music.lyrics"), QStringLiteral("歌词") },
        { QStringLiteral("music.lyricsLoading"), QStringLiteral("正在加载歌词…") },
        { QStringLiteral("music.lyricsEmpty"), QStringLiteral("这首歌暂无歌词") },
        { QStringLiteral("music.lyricsError"), QStringLiteral("歌词加载失败") },
        { QStringLiteral("music.retry"), QStringLiteral("重试") },
        { QStringLiteral("music.follow"), QStringLiteral("回到当前歌词") },
        { QStringLiteral("music.nowPlaying"), QStringLiteral("正在播放") },
        { QStringLiteral("music.albumCount"), QStringLiteral("%1 张专辑") },
        { QStringLiteral("music.open"), QStringLiteral("查看专辑") },
        { QStringLiteral("music.empty"), QStringLiteral("暂无内容") },
        { QStringLiteral("music.noResults"), QStringLiteral("没有匹配的音乐") },
        { QStringLiteral("music.next"), QStringLiteral("下一页") },
        { QStringLiteral("music.prev"), QStringLiteral("上一页") },
        { QStringLiteral("music.star"), QStringLiteral("加入收藏") },
        { QStringLiteral("music.unstar"), QStringLiteral("取消收藏") },
        { QStringLiteral("music.network"), QStringLiteral("无法连接 Navidrome，请检查服务地址和证书设置。") },
        { QStringLiteral("music.auth"), QStringLiteral("Navidrome 登录失败，请检查用户名和密码。") },
        { QStringLiteral("music.invalid"), QStringLiteral("Subsonic 响应异常，请检查 Navidrome 服务根地址和访问权限。") },
        { QStringLiteral("music.credentials"), QStringLiteral("系统凭据存储不可用，下次打开服务时需要重新登录。") },
        { QStringLiteral("nav.settings"), QStringLiteral("设置") },
        { QStringLiteral("nav.chooseSource"), QStringLiteral("选择或添加媒体来源") },
        { QStringLiteral("action.add"), QStringLiteral("添加") },
        { QStringLiteral("action.edit"), QStringLiteral("编辑") },
        { QStringLiteral("action.more"), QStringLiteral("更多") },
        { QStringLiteral("action.done"), QStringLiteral("完成") },
        { QStringLiteral("action.refresh"), QStringLiteral("刷新") },
        { QStringLiteral("action.back"), QStringLiteral("返回") },
        { QStringLiteral("action.backToServices"), QStringLiteral("服务") },
        { QStringLiteral("action.dismiss"), QStringLiteral("关闭") },
        { QStringLiteral("action.save"), QStringLiteral("保存") },
        { QStringLiteral("action.ok"), QStringLiteral("确定") },
        { QStringLiteral("action.cancel"), QStringLiteral("取消") },
        { QStringLiteral("action.delete"), QStringLiteral("删除") },
        { QStringLiteral("action.play"), QStringLiteral("播放") },
        { QStringLiteral("action.viewDetails"), QStringLiteral("查看详情") },
        { QStringLiteral("action.continue"), QStringLiteral("继续播放") },
        { QStringLiteral("action.pause"), QStringLiteral("暂停") },
        { QStringLiteral("action.resume"), QStringLiteral("继续") },
        { QStringLiteral("action.stop"), QStringLiteral("停止") },
        { QStringLiteral("action.exitPlayback"), QStringLiteral("退出") },
        { QStringLiteral("action.fullscreen"), QStringLiteral("全屏") },
        { QStringLiteral("action.pictureInPicture"), QStringLiteral("小窗播放") },
        { QStringLiteral("action.restorePlayer"), QStringLiteral("恢复播放器") },
        { QStringLiteral("action.pinPlayer"), QStringLiteral("窗口置顶") },
        { QStringLiteral("action.unpinPlayer"), QStringLiteral("取消置顶") },
        { QStringLiteral("player.windowMoveFailed"), QStringLiteral("无法将视频切换到另一个窗口。") },
        { QStringLiteral("action.exitFullscreen"), QStringLiteral("退出全屏") },
        { QStringLiteral("action.forward15"), QStringLiteral("+15 秒") },
        { QStringLiteral("action.rewind15"), QStringLiteral("-15 秒") },
        { QStringLiteral("action.previous"), QStringLiteral("上一首") },
        { QStringLiteral("action.next"), QStringLiteral("下一首") },
        { QStringLiteral("dialog.passwordTitle"), QStringLiteral("需要密码") },
        { QStringLiteral("dialog.serviceTitle"), QStringLiteral("服务") },
        { QStringLiteral("dialog.deleteTitle"), QStringLiteral("删除服务") },
        { QStringLiteral("dialog.deletePrompt"), QStringLiteral("移除此服务卡片？") },
        { QStringLiteral("dialog.deleteLocalData"), QStringLiteral("同时删除本地 Token 和缓存数据") },
        { QStringLiteral("dialog.exitPlaybackTitle"), QStringLiteral("退出播放？") },
        { QStringLiteral("dialog.exitPlaybackPrompt"), QStringLiteral("播放将停止，并返回上一页。") },
        { QStringLiteral("form.serviceName"), QStringLiteral("服务名称") },
        { QStringLiteral("form.serverUrl"), QStringLiteral("https://server.example.com") },
        { QStringLiteral("form.username"), QStringLiteral("用户名") },
        { QStringLiteral("form.password"), QStringLiteral("密码") },
        { QStringLiteral("form.autoLogin"), QStringLiteral("自动登录") },
        { QStringLiteral("form.selfSigned"), QStringLiteral("允许自签名证书") },
        { QStringLiteral("status.autoLogin"), QStringLiteral("自动登录") },
        { QStringLiteral("status.passwordRequired"), QStringLiteral("需要密码") },
        { QStringLiteral("status.ready"), QStringLiteral("可用") },
        { QStringLiteral("status.noSession"), QStringLiteral("无会话") },
        { QStringLiteral("status.openingService"), QStringLiteral("正在打开服务") },
        { QStringLiteral("empty.noServices"), QStringLiteral("还没有服务") },
        { QStringLiteral("empty.addService"), QStringLiteral("添加服务") },
        { QStringLiteral("local.title"), QStringLiteral("本地播放") },
        { QStringLiteral("local.subtitle"), QStringLiteral("浏览并播放此设备中保存的视频") },
        { QStringLiteral("local.builtIn"), QStringLiteral("内置功能") },
        { QStringLiteral("local.folderCount"), QStringLiteral("%1 个目录") },
        { QStringLiteral("local.addFolder"), QStringLiteral("添加目录") },
        { QStringLiteral("local.foldersTitle"), QStringLiteral("视频目录") },
        { QStringLiteral("local.foldersSubtitle"), QStringLiteral("仅浏览所选目录，不生成元数据或海报") },
        { QStringLiteral("local.noFolders"), QStringLiteral("尚未添加本地目录") },
        { QStringLiteral("local.noFoldersHint"), QStringLiteral("添加一个包含视频文件的目录") },
        { QStringLiteral("local.folderUnavailable"), QStringLiteral("该目录不可用或无法读取") },
        { QStringLiteral("local.fileUnavailable"), QStringLiteral("该视频文件已不可用") },
        { QStringLiteral("local.unavailable"), QStringLiteral("不可用") },
        { QStringLiteral("local.available"), QStringLiteral("可用") },
        { QStringLiteral("local.remove"), QStringLiteral("移除") },
        { QStringLiteral("local.back"), QStringLiteral("返回") },
        { QStringLiteral("local.noVideos"), QStringLiteral("此处没有文件夹或视频") },
        { QStringLiteral("local.noVideosHint"), QStringLiteral("支持的视频文件会自动显示") },
        { QStringLiteral("local.loading"), QStringLiteral("正在读取本地目录") },
        { QStringLiteral("local.folder"), QStringLiteral("文件夹") },
        { QStringLiteral("local.video"), QStringLiteral("视频") },
        { QStringLiteral("local.dropVideo"), QStringLiteral("拖放视频以播放") },
        { QStringLiteral("local.dropVideoHint"), QStringLiteral("松开即可打开此本地视频") },
        { QStringLiteral("local.dropUnsupported"), QStringLiteral("请拖放受支持的本地视频文件") },
        { QStringLiteral("link.title"), QStringLiteral("链接播放") },
        { QStringLiteral("link.subtitle"), QStringLiteral("播放 HTTP/HTTPS 直接媒体和 HLS 视频流") },
        { QStringLiteral("link.protocols"), QStringLiteral("HTTP/HTTPS · HLS") },
        { QStringLiteral("link.formTitle"), QStringLiteral("打开媒体链接") },
        { QStringLiteral("link.formSubtitle"), QStringLiteral("粘贴直接媒体地址或 HLS 清单，使用内置播放器播放") },
        { QStringLiteral("link.address"), QStringLiteral("播放链接") },
        { QStringLiteral("link.placeholder"), QStringLiteral("https://media.example.com/video.mp4 或 index.m3u8") },
        { QStringLiteral("link.playNow"), QStringLiteral("立即播放") },
        { QStringLiteral("link.supportedHint"), QStringLiteral("支持直接媒体地址和 HLS 清单；IPTV 频道列表请通过 IPTV 添加。") },
        { QStringLiteral("link.historyStorage"), QStringLiteral("播放过的链接会保存在本机，可从历史记录中再次打开。") },
        { QStringLiteral("link.historyTitle"), QStringLiteral("播放历史") },
        { QStringLiteral("link.historySubtitle"), QStringLiteral("按照播放日期保存，点击记录即可再次播放。") },
        { QStringLiteral("link.historyEmpty"), QStringLiteral("暂无链接播放历史") },
        { QStringLiteral("link.playAgain"), QStringLiteral("再次播放") },
        { QStringLiteral("link.deleteHistory"), QStringLiteral("删除") },
        { QStringLiteral("link.historyLoadFailed"), QStringLiteral("无法加载链接播放历史") },
        { QStringLiteral("link.historyDeleteFailed"), QStringLiteral("无法删除这条历史记录") },
        { QStringLiteral("link.historyInvalid"), QStringLiteral("这条历史记录中的播放链接已失效") },
        { QStringLiteral("link.mediaType"), QStringLiteral("链接视频流") },
        { QStringLiteral("link.errorEmpty"), QStringLiteral("请输入播放链接") },
        { QStringLiteral("link.errorTooLong"), QStringLiteral("播放链接过长") },
        { QStringLiteral("link.errorInvalid"), QStringLiteral("请输入有效的 HTTP 或 HTTPS 绝对链接") },
        { QStringLiteral("link.errorScheme"), QStringLiteral("仅支持 HTTP 和 HTTPS 播放链接") },
        { QStringLiteral("link.errorHost"), QStringLiteral("播放链接必须包含主机地址") },
        { QStringLiteral("link.errorCredentials"), QStringLiteral("暂不支持在播放链接中嵌入账号或密码") },
        { QStringLiteral("globalHistory.title"), QStringLiteral("全局历史") },
        { QStringLiteral("globalHistory.subtitle"), QStringLiteral("汇总各个媒体来源的播放历史") },
        { QStringLiteral("globalHistory.cardSubtitle"), QStringLiteral("集中查看并继续播放各类来源中的内容") },
        { QStringLiteral("globalHistory.builtIn"), QStringLiteral("全部来源") },
        { QStringLiteral("m3u8s.title"), QStringLiteral("M3U8S 视频管理") },
        { QStringLiteral("m3u8s.subtitle"), QStringLiteral("创建加密 HLS 视频包并管理本机 TSSL 密钥") },
        { QStringLiteral("m3u8s.cardSubtitle"), QStringLiteral("AES-256-GCM 打包与本机密钥存储") },
        { QStringLiteral("m3u8s.builtIn"), QStringLiteral("安全 HLS") },
        { QStringLiteral("m3u8s.packageCount"), QStringLiteral("%1 个 TSSL 密钥包") },
        { QStringLiteral("m3u8s.createTitle"), QStringLiteral("创建加密视频包") },
        { QStringLiteral("m3u8s.createSubtitle"), QStringLiteral("可选择一个或多个本地视频。每个待上传目录仅包含 M3U8S 清单和经过认证的 TS 分片；TSSL 密钥只保存在本机。") },
        { QStringLiteral("m3u8s.createAction"), QStringLiteral("选择视频或文件夹并创建") },
        { QStringLiteral("m3u8s.sourceDialogTitle"), QStringLiteral("选择打包来源") },
        { QStringLiteral("m3u8s.addVideos"), QStringLiteral("添加视频") },
        { QStringLiteral("m3u8s.addFolder"), QStringLiteral("添加文件夹") },
        { QStringLiteral("m3u8s.chooseFolders"), QStringLiteral("选择文件夹") },
        { QStringLiteral("m3u8s.startCreating"), QStringLiteral("开始创建") },
        { QStringLiteral("m3u8s.noSelectedSources"), QStringLiteral("请添加一个或多个视频或文件夹，文件夹会被递归扫描。") },
        { QStringLiteral("m3u8s.selectedSourceCount"), QStringLiteral("已选择 %1 个来源") },
        { QStringLiteral("action.remove"), QStringLiteral("移除") },
        { QStringLiteral("m3u8s.phase.discovering"), QStringLiteral("正在扫描文件夹并准备输出目录结构") },
        { QStringLiteral("m3u8s.discoveringStatus"), QStringLiteral("正在递归查找所选文件夹中的视频……") },
        { QStringLiteral("m3u8s.videoFiles"), QStringLiteral("视频文件 (*.mp4 *.mkv *.mov *.avi *.webm *.m4v *.ts *.mts *.m2ts)") },
        { QStringLiteral("m3u8s.invalidVideo"), QStringLiteral("选择的视频不可用或不是本地文件") },
        { QStringLiteral("m3u8s.outputDirectory"), QStringLiteral("输出目录") },
        { QStringLiteral("m3u8s.outputTarget"), QStringLiteral("输出目标") },
        { QStringLiteral("m3u8s.outputLocal"), QStringLiteral("本地目录") },
        { QStringLiteral("m3u8s.outputWebDav"), QStringLiteral("WebDAV 目录") },
        { QStringLiteral("m3u8s.chooseRemoteFolder"), QStringLiteral("选择远程目录") },
        { QStringLiteral("m3u8s.fallbackDirectory"), QStringLiteral("本地失败保留目录") },
        { QStringLiteral("m3u8s.temporaryDirectory"), QStringLiteral("临时目录") },
        { QStringLiteral("m3u8s.temporaryDirectoryUnset"), QStringLiteral("请选择自定义临时目录") },
        { QStringLiteral("m3u8s.keepSuccessfulLocal"), QStringLiteral("上传成功后仍在本地保留视频包") },
        { QStringLiteral("m3u8s.uploadProgress"), QStringLiteral("WebDAV 上传") },
        { QStringLiteral("m3u8s.remoteFolderTitle"), QStringLiteral("选择 WebDAV 目录") },
        { QStringLiteral("m3u8s.webDavService"), QStringLiteral("WebDAV 服务") },
        { QStringLiteral("m3u8s.remoteBack"), QStringLiteral("返回上级") },
        { QStringLiteral("m3u8s.useRemoteFolder"), QStringLiteral("使用此目录") },
        { QStringLiteral("m3u8s.chooseFolder"), QStringLiteral("选择目录") },
        { QStringLiteral("m3u8s.containerFormat"), QStringLiteral("输出格式") },
        { QStringLiteral("m3u8s.formatM3u8s"), QStringLiteral("M3U8S 目录格式（兼容旧版本）") },
        { QStringLiteral("m3u8s.formatM3u8sp"), QStringLiteral("M3U8SP 单文件格式（推荐）") },
        { QStringLiteral("m3u8s.videoEncoding"), QStringLiteral("视频编码") },
        { QStringLiteral("m3u8s.audioEncoding"), QStringLiteral("音频编码") },
        { QStringLiteral("m3u8s.videoQuality"), QStringLiteral("视频质量") },
        { QStringLiteral("m3u8s.encodingCopy"), QStringLiteral("保留原格式（直接复制）") },
        { QStringLiteral("m3u8s.encodingH264"), QStringLiteral("H.264（AVC）") },
        { QStringLiteral("m3u8s.encodingH265"), QStringLiteral("H.265（HEVC）") },
        { QStringLiteral("m3u8s.encodingAuto"), QStringLiteral("自动（指定编码直接复制）") },
        { QStringLiteral("m3u8s.autoCopyCodecs"), QStringLiteral("以下输入编码无需重新编码") },
        { QStringLiteral("m3u8s.autoTarget"), QStringLiteral("其他视频编码为") },
        { QStringLiteral("m3u8s.autoCodecH264"), QStringLiteral("H.264") },
        { QStringLiteral("m3u8s.autoCodecH265"), QStringLiteral("H.265") },
        { QStringLiteral("m3u8s.audioAac"), QStringLiteral("AAC") },
        { QStringLiteral("m3u8s.qualityHigh"), QStringLiteral("高质量") },
        { QStringLiteral("m3u8s.qualityBalanced"), QStringLiteral("均衡") },
        { QStringLiteral("m3u8s.qualityCompact"), QStringLiteral("较小体积") },
        { QStringLiteral("m3u8s.segmentDuration"), QStringLiteral("分片时长") },
        { QStringLiteral("m3u8s.parallelJobs"), QStringLiteral("并行打包任务数") },
        { QStringLiteral("m3u8s.seconds"), QStringLiteral("%1 秒") },
        { QStringLiteral("m3u8s.jobs"), QStringLiteral("%1 个任务") },
        { QStringLiteral("m3u8s.ffmpegReady"), QStringLiteral("FFmpeg 已就绪") },
        { QStringLiteral("m3u8s.ffmpegMissing"), QStringLiteral("未找到 FFmpeg") },
        { QStringLiteral("m3u8s.ffmpegProbing"), QStringLiteral("正在检测 FFmpeg") },
        { QStringLiteral("m3u8s.ffmpegIncompatible"), QStringLiteral("FFmpeg 不可用") },
        { QStringLiteral("m3u8s.ffmpegWarning.title"), QStringLiteral("FFmpeg 不可用") },
        { QStringLiteral("m3u8s.ffmpegWarning.intro"), QStringLiteral("Vesper 未检测到可用的 FFmpeg，M3U8S 视频打包功能已停用。播放及其他所有功能均可正常使用。") },
        { QStringLiteral("m3u8s.ffmpegWarning.reason"), QStringLiteral("原因：%1") },
        { QStringLiteral("m3u8s.ffmpegWarning.requirement"), QStringLiteral("M3U8S 打包只要求 FFmpeg 5.0 或更高版本，当前的通用构建都满足；缺编码器等情况由打包任务自身报错。") },
        { QStringLiteral("m3u8s.ffmpegWarning.action"), QStringLiteral("请安装 FFmpeg 并确保 ffmpeg 在 PATH 中，将其放在 Vesper 同目录下，或直接在 M3U8S 页面手动选择 FFmpeg 可执行文件。") },
        { QStringLiteral("m3u8s.ffmpegWarning.download"), QStringLiteral("打开 FFmpeg 下载页") },
        { QStringLiteral("m3u8s.ffmpegPath"), QStringLiteral("FFmpeg 路径") },
        { QStringLiteral("m3u8s.ffmpegPathAuto"), QStringLiteral("自动检测（程序目录与 PATH）") },
        { QStringLiteral("m3u8s.chooseFfmpeg"), QStringLiteral("选择 FFmpeg") },
        { QStringLiteral("m3u8s.ffmpegPathClear"), QStringLiteral("恢复自动检测") },
        { QStringLiteral("m3u8s.ffmpegReprobe"), QStringLiteral("重新检测") },
        { QStringLiteral("m3u8s.ffmpegPathEffective"), QStringLiteral("实际使用：%1") },
        { QStringLiteral("m3u8s.ffmpegPathLast"), QStringLiteral("上次检测到的程序：%1") },
        { QStringLiteral("m3u8s.ffmpegPathLocked"), QStringLiteral("打包进行中不能修改 FFmpeg 路径。") },
        { QStringLiteral("m3u8s.ffmpegPathIgnored"), QStringLiteral("所选 FFmpeg 不存在或不可执行，已改用自动检测：%1") },
        { QStringLiteral("m3u8s.ffmpegPathNone"), QStringLiteral("未找到可用的 FFmpeg") },
        { QStringLiteral("m3u8s.ffmpegFilterWindows"), QStringLiteral("FFmpeg (ffmpeg.exe *.exe)") },
        { QStringLiteral("m3u8s.ffmpegFilter"), QStringLiteral("FFmpeg (ffmpeg*)") },
        { QStringLiteral("m3u8s.phase.segmenting"), QStringLiteral("正在准备并切分视频") },
        { QStringLiteral("m3u8s.phase.probing"), QStringLiteral("正在检查源视频") },
        { QStringLiteral("m3u8s.phase.encrypting"), QStringLiteral("正在加密并验证 TS 分片") },
        { QStringLiteral("m3u8s.phase.archiving"), QStringLiteral("正在创建 M3U8SP 单文件容器") },
        { QStringLiteral("m3u8s.phase.finalizing"), QStringLiteral("正在发布媒体并在本机保存 TSSL 密钥") },
        { QStringLiteral("m3u8s.phase.uploading"), QStringLiteral("正在上传视频包到 WebDAV") },
        { QStringLiteral("m3u8s.phase.canceling"), QStringLiteral("正在取消并清理临时文件") },
        { QStringLiteral("m3u8s.phase.parallel"), QStringLiteral("正在并行打包多个视频") },
        { QStringLiteral("m3u8s.processingStatus"), QStringLiteral("正在打包，原始视频不会被修改。") },
        { QStringLiteral("m3u8s.completedStatus"), QStringLiteral("打包完成，共生成 %1 个加密 TS 分片") },
        { QStringLiteral("m3u8s.failedStatus"), QStringLiteral("视频包创建失败") },
        { QStringLiteral("m3u8s.canceledStatus"), QStringLiteral("已取消视频包创建") },
        { QStringLiteral("m3u8s.batchProcessingStatus"), QStringLiteral("正在处理第 %1 / %2 个：%3") },
        { QStringLiteral("m3u8s.batchParallelProcessingStatus"), QStringLiteral("已完成 %1 / %2 个视频包（当前并行 %3 个）") },
        { QStringLiteral("m3u8s.batchCompletedStatus"), QStringLiteral("批量处理完成：成功生成 %1 个视频包，共 %2 个加密 TS 分片") },
        { QStringLiteral("m3u8s.batchPartialStatus"), QStringLiteral("批量处理完成：成功 %1 个，失败 %2 个，共 %3 个加密 TS 分片") },
        { QStringLiteral("m3u8s.batchFailedStatus"), QStringLiteral("批量处理完成：%1 个文件全部失败") },
        { QStringLiteral("m3u8s.batchCanceledStatus"), QStringLiteral("已取消批量处理，%1 / %2 个文件已处理") },
        { QStringLiteral("m3u8s.batchFileFailure"), QStringLiteral("%1：%2") },
        { QStringLiteral("m3u8s.batchMoreFailures"), QStringLiteral("另外 %1 项失败详情请查看应用日志。") },
        { QStringLiteral("m3u8s.savedTitle"), QStringLiteral("已保存的 TSSL 密钥包") },
        { QStringLiteral("m3u8s.savedSubtitle"), QStringLiteral("密钥仅保存在本机，并通过 4096 字符识别码与 M3U8S 清单匹配") },
        { QStringLiteral("m3u8s.noPackages"), QStringLiteral("尚未保存 TSSL 密钥包") },
        { QStringLiteral("m3u8s.noPackagesHint"), QStringLiteral("创建加密视频包或导入 TSSL 备份") },
        { QStringLiteral("m3u8s.identifier"), QStringLiteral("识别码") },
        { QStringLiteral("m3u8s.identifierLength"), QStringLiteral("%1 个字符") },
        { QStringLiteral("m3u8s.segments"), QStringLiteral("%1 个 TS 分片") },
        { QStringLiteral("m3u8s.importTssl"), QStringLiteral("导入 TSSL") },
        { QStringLiteral("m3u8s.exportTssl"), QStringLiteral("导出 TSSL") },
        { QStringLiteral("m3u8s.batchExportTssl"), QStringLiteral("批量导出 TSSL") },
        { QStringLiteral("m3u8s.exportAllTssl"), QStringLiteral("导出全部 TSSL") },
        { QStringLiteral("m3u8s.batchExportTitle"), QStringLiteral("批量导出 TSSL") },
        { QStringLiteral("m3u8s.batchExportPrompt"), QStringLiteral("请选择需要导出的有效密钥包，也可以直接导出全部密钥包。") },
        { QStringLiteral("m3u8s.batchExportSelectedCount"), QStringLiteral("已选择 %1 项") },
        { QStringLiteral("m3u8s.batchExportSelectAll"), QStringLiteral("全选") },
        { QStringLiteral("m3u8s.batchExportClear"), QStringLiteral("清空") },
        { QStringLiteral("m3u8s.batchExportSelected"), QStringLiteral("导出所选") },
        { QStringLiteral("m3u8s.batchExportAll"), QStringLiteral("全部导出") },
        { QStringLiteral("m3u8s.batchExportDestination"), QStringLiteral("选择 TSSL 备份导出目录") },
        { QStringLiteral("m3u8s.batchExportingStatus"), QStringLiteral("正在导出 %1 个 TSSL 备份...") },
        { QStringLiteral("m3u8s.batchExportedStatus"), QStringLiteral("已导出 %1 个 TSSL 备份") },
        { QStringLiteral("m3u8s.batchExportFailedStatus"), QStringLiteral("批量导出 TSSL 失败") },
        { QStringLiteral("m3u8s.batchExportEmpty"), QStringLiteral("请至少选择一个有效的 TSSL 密钥包") },
        { QStringLiteral("m3u8s.allDates"), QStringLiteral("全部日期") },
        { QStringLiteral("m3u8s.filterDate"), QStringLiteral("保存日期") },
        { QStringLiteral("m3u8s.loadMore"), QStringLiteral("继续加载 10 个") },
        { QStringLiteral("m3u8s.loading"), QStringLiteral("正在加载密钥包") },
        { QStringLiteral("m3u8s.loadingHint"), QStringLiteral("每次只解析当前页") },
        { QStringLiteral("m3u8s.batchManage"), QStringLiteral("批量管理") },
        { QStringLiteral("m3u8s.batchDone"), QStringLiteral("完成") },
        { QStringLiteral("m3u8s.batchSelectedCount"), QStringLiteral("已选择 %1 项") },
        { QStringLiteral("m3u8s.batchSelectVisible"), QStringLiteral("全选当前结果") },
        { QStringLiteral("m3u8s.batchDelete"), QStringLiteral("删除所选") },
        { QStringLiteral("m3u8s.batchDeleteTitle"), QStringLiteral("批量删除 TSSL") },
        { QStringLiteral("m3u8s.batchDeletePrompt"), QStringLiteral("确定永久删除选中的 %1 个本地 TSSL 密钥包吗？此操作无法撤销。") },
        { QStringLiteral("m3u8s.batchDeletingStatus"), QStringLiteral("正在删除 %1 个 TSSL 密钥包...") },
        { QStringLiteral("m3u8s.batchDeletedStatus"), QStringLiteral("已删除 %1 个 TSSL 密钥包") },
        { QStringLiteral("m3u8s.batchDeleteFailedStatus"), QStringLiteral("批量删除 TSSL 失败") },
        { QStringLiteral("m3u8s.batchDeleteEmpty"), QStringLiteral("请至少选择一个 TSSL 密钥包") },
        { QStringLiteral("m3u8s.noDateResults"), QStringLiteral("所选日期没有保存的 TSSL 密钥包") },
        { QStringLiteral("m3u8s.deleteTssl"), QStringLiteral("删除 TSSL") },
        { QStringLiteral("m3u8s.deleteTitle"), QStringLiteral("删除本机 TSSL？") },
        { QStringLiteral("m3u8s.deletePrompt"), QStringLiteral("删除后，本机将无法解密与该密钥包对应的视频。") },
        { QStringLiteral("m3u8s.openStorage"), QStringLiteral("打开密钥目录") },
        { QStringLiteral("m3u8s.openOutput"), QStringLiteral("打开输出目录") },
        { QStringLiteral("m3u8s.restoredStatus"), QStringLiteral("TSSL 已导入本机密钥存储") },
        { QStringLiteral("m3u8s.exportedStatus"), QStringLiteral("TSSL 备份已导出") },
        { QStringLiteral("m3u8s.tsslAlreadyExists"), QStringLiteral("该TSSL已存在") },
        { QStringLiteral("m3u8s.deletedStatus"), QStringLiteral("本机 TSSL 密钥包已删除") },
        { QStringLiteral("m3u8s.invalidPackage"), QStringLiteral("所选 TSSL 密钥包已不可用") },
        { QStringLiteral("m3u8s.invalidSavedPackage"), QStringLiteral("旧版或无效的 TSSL 密钥包") },
        { QStringLiteral("m3u8s.chooseVideo"), QStringLiteral("选择要打包的视频（可多选）") },
        { QStringLiteral("m3u8s.chooseOutput"), QStringLiteral("选择输出目录") },
        { QStringLiteral("m3u8s.chooseFallback"), QStringLiteral("选择上传失败时的本地目录") },
        { QStringLiteral("m3u8s.chooseTemporary"), QStringLiteral("选择临时目录") },
        { QStringLiteral("m3u8s.invalidWebDavOutput"), QStringLiteral("请选择已保存的 WebDAV 服务和远程目录") },
        { QStringLiteral("m3u8s.invalidFallback"), QStringLiteral("请选择可用且可写的本地保留目录") },
        { QStringLiteral("m3u8s.invalidTemporary"), QStringLiteral("请选择可用且可写的临时目录") },
        { QStringLiteral("m3u8s.uploadingStatus"), QStringLiteral("正在将已完成的视频包上传到 WebDAV……") },
        { QStringLiteral("m3u8s.uploadFailedStatus"), QStringLiteral("WebDAV 上传失败：%1") },
        { QStringLiteral("m3u8s.uploadPartialStatus"), QStringLiteral("打包完成；%1 个 WebDAV 上传失败，文件已保存在本地") },
        { QStringLiteral("m3u8s.uploadCompletedStatus"), QStringLiteral("打包和 WebDAV 上传已完成") },
        { QStringLiteral("m3u8s.invalidOutput"), QStringLiteral("请选择可用且可写的输出目录") },
        { QStringLiteral("m3u8s.openFolderFailed"), QStringLiteral("无法打开该目录") },
        { QStringLiteral("globalHistory.localIndex"), QStringLiteral("本地索引") },
        { QStringLiteral("globalHistory.total"), QStringLiteral("播放记录") },
        { QStringLiteral("globalHistory.inProgress"), QStringLiteral("观看中") },
        { QStringLiteral("globalHistory.activeDays"), QStringLiteral("活跃天数") },
        { QStringLiteral("globalHistory.week"), QStringLiteral("近 7 日记录分布") },
        { QStringLiteral("globalHistory.today"), QStringLiteral("今天") },
        { QStringLiteral("globalHistory.yesterday"), QStringLiteral("昨天") },
        { QStringLiteral("globalHistory.remaining"), QStringLiteral("剩余 %1") },
        { QStringLiteral("history.cleanup"), QStringLiteral("自动清理 · %1 天") },
        { QStringLiteral("history.cleanupTitle"), QStringLiteral("自动清理历史记录") },
        { QStringLiteral("history.keep"), QStringLiteral("保留天数") },
        { QStringLiteral("history.cleanupHint"), QStringLiteral("可保留 1–3650 天，今天算第 1 天。所有来源的播放记录、链接历史和使用统计（含隐私记录）过期后都会自动删除。") },
        { QStringLiteral("history.cleanupWarning"), QStringLiteral("保存后将立即删除超出新期限的记录，无法恢复。") },
        { QStringLiteral("history.saveDelete"), QStringLiteral("保存并删除") },
        { QStringLiteral("globalHistory.recordCount"), QStringLiteral("已显示 %1 / %2 条") },
        { QStringLiteral("globalHistory.recentTitle"), QStringLiteral("最近播放") },
        { QStringLiteral("globalHistory.recentSubtitle"), QStringLiteral("同一媒体仅保留最近一次播放记录") },
        { QStringLiteral("globalHistory.manageByDay"), QStringLiteral("按天管理") },
        { QStringLiteral("globalHistory.batch"), QStringLiteral("批量管理") },
        { QStringLiteral("globalHistory.selectLoaded"), QStringLiteral("全选已加载") },
        { QStringLiteral("globalHistory.selectAll"), QStringLiteral("全选") },
        { QStringLiteral("globalHistory.clearSelection"), QStringLiteral("取消全选") },
        { QStringLiteral("globalHistory.selected"), QStringLiteral("已选 %1 条") },
        { QStringLiteral("globalHistory.removeSelected"), QStringLiteral("删除所选") },
        { QStringLiteral("globalHistory.cleanInvalid"), QStringLiteral("清理失效记录") },
        { QStringLiteral("globalHistory.scan"), QStringLiteral("正在检查记录…") },
        { QStringLiteral("globalHistory.deleting"), QStringLiteral("正在删除…") },
        { QStringLiteral("globalHistory.review"), QStringLiteral("确认删除所选记录") },
        { QStringLiteral("globalHistory.invalidHint"), QStringLiteral("已检查当前筛选下的全部记录，包括文件缺失、链接无效或来源已移除的记录。跳过隐藏服务和无法访问的目录，不联网检测。") },
        { QStringLiteral("globalHistory.emptyInvalid"), QStringLiteral("当前筛选下未发现失效记录") },
        { QStringLiteral("globalHistory.deleteHint"), QStringLiteral("仅删除播放记录，保留媒体文件和使用统计。删除后无法恢复。") },
        { QStringLiteral("globalHistory.confirm"), QStringLiteral("删除 %1 条") },
        { QStringLiteral("globalHistory.removed"), QStringLiteral("已删除 %1 条记录") },
        { QStringLiteral("globalHistory.batchFailed"), QStringLiteral("批量删除失败，请重试") },
        { QStringLiteral("globalHistory.managementTitle"), QStringLiteral("按天管理播放历史") },
        { QStringLiteral("globalHistory.managementDate"), QStringLiteral("播放日期") },
        { QStringLiteral("globalHistory.managementEmpty"), QStringLiteral("这一天没有播放历史") },
        { QStringLiteral("globalHistory.managementDelete"), QStringLiteral("删除当天历史") },
        { QStringLiteral("globalHistory.managementDeleteTitle"), QStringLiteral("删除当天历史？") },
        { QStringLiteral("globalHistory.managementDeletePrompt"), QStringLiteral("将永久删除 %1 的全部播放记录。") },
        { QStringLiteral("globalHistory.managementLoadFailed"), QStringLiteral("无法加载这一天的播放历史") },
        { QStringLiteral("globalHistory.managementDeleteFailed"), QStringLiteral("无法删除这一天的播放历史") },
        { QStringLiteral("globalHistory.managementInvalidDate"), QStringLiteral("选择的播放日期无效") },
        { QStringLiteral("globalHistory.filterAll"), QStringLiteral("全部") },
        { QStringLiteral("globalHistory.sourceEmby"), QStringLiteral("Emby") },
        { QStringLiteral("globalHistory.sourceJellyfin"), QStringLiteral("Jellyfin") },
        { QStringLiteral("globalHistory.sourceWebDav"), QStringLiteral("WebDAV") },
        { QStringLiteral("globalHistory.sourceIptv"), QStringLiteral("IPTV") },
        { QStringLiteral("globalHistory.sourceLocal"), QStringLiteral("本地") },
        { QStringLiteral("globalHistory.sourceLink"), QStringLiteral("链接") },
        { QStringLiteral("globalHistory.privateIncluded"), QStringLiteral("包含隐私记录") },
        { QStringLiteral("globalHistory.privateBadge"), QStringLiteral("隐私") },
        { QStringLiteral("globalHistory.unavailable"), QStringLiteral("不可用") },
        { QStringLiteral("globalHistory.completed"), QStringLiteral("已看完") },
        { QStringLiteral("globalHistory.resumeAt"), QStringLiteral("从 %1 继续") },
        { QStringLiteral("globalHistory.started"), QStringLiteral("已开始") },
        { QStringLiteral("globalHistory.empty"), QStringLiteral("暂无播放历史") },
        { QStringLiteral("globalHistory.emptyHint"), QStringLiteral("内容开始播放后会记录在这里") },
        { QStringLiteral("globalHistory.loading"), QStringLiteral("正在加载播放历史") },
        { QStringLiteral("globalHistory.loadingHint"), QStringLiteral("正在读取本地历史索引") },
        { QStringLiteral("globalHistory.loadMore"), QStringLiteral("加载更多") },
        { QStringLiteral("globalHistory.loadFailed"), QStringLiteral("无法加载播放历史") },
        { QStringLiteral("globalHistory.deleteFailed"), QStringLiteral("无法删除这条历史记录") },
        { QStringLiteral("globalHistory.invalid"), QStringLiteral("这条播放历史已失效") },
        { QStringLiteral("globalHistory.localUnavailable"), QStringLiteral("该本地媒体文件已不可用") },
        { QStringLiteral("globalHistory.linkExpired"), QStringLiteral("保存的播放链接已失效") },
        { QStringLiteral("globalHistory.serviceUnavailable"), QStringLiteral("来源服务不可用或已被移除") },
        { QStringLiteral("globalHistory.channelUnavailable"), QStringLiteral("播放列表中已找不到该 IPTV 频道") },
        { QStringLiteral("globalHistory.webDavUnavailable"), QStringLiteral("该 WebDAV 内容已无法从当前服务访问") },
        { QStringLiteral("section.continueWatching"), QStringLiteral("继续观看") },
        { QStringLiteral("section.continueSubtitle"), QStringLiteral("点击后进入媒体详情页") },
        { QStringLiteral("section.noProgress"), QStringLiteral("暂无继续观看内容") },
        { QStringLiteral("section.libraries"), QStringLiteral("媒体库") },
        { QStringLiteral("section.librariesSubtitle"), QStringLiteral("浏览服务器媒体分类") },
        { QStringLiteral("search.serverPlaceholder"), QStringLiteral("搜索所有影片") },
        { QStringLiteral("search.action"), QStringLiteral("搜索") },
        { QStringLiteral("search.clear"), QStringLiteral("清除搜索") },
        { QStringLiteral("search.results"), QStringLiteral("搜索结果") },
        { QStringLiteral("search.resultsFor"), QStringLiteral("搜索内容") },
        { QStringLiteral("search.resultCount"), QStringLiteral("%1 个结果") },
        { QStringLiteral("search.noResults"), QStringLiteral("没有找到匹配的影片") },
        { QStringLiteral("search.noResultsHint"), QStringLiteral("请尝试更短的片名或其他关键词") },
        { QStringLiteral("search.loading"), QStringLiteral("正在搜索服务器") },
        { QStringLiteral("search.loadingHint"), QStringLiteral("正在从当前服务器读取匹配影片") },
        { QStringLiteral("loading.home"), QStringLiteral("正在加载主页面") },
        { QStringLiteral("loading.homeHint"), QStringLiteral("正在读取媒体库和继续观看") },
        { QStringLiteral("loading.library"), QStringLiteral("正在加载媒体库") },
        { QStringLiteral("loading.libraryHint"), QStringLiteral("正在从服务器读取媒体条目") },
        { QStringLiteral("details.noOverview"), QStringLiteral("暂无简介。") },
        { QStringLiteral("details.seasonsEpisodes"), QStringLiteral("季与剧集") },
        { QStringLiteral("details.noSeasons"), QStringLiteral("暂无季集信息") },
        { QStringLiteral("details.castCrew"), QStringLiteral("演职人员") },
        { "details.mediaInfo", "媒体信息" },
        { "details.previousStream", "上一条媒体流" },
        { "details.nextStream", "下一条媒体流" },
        { "stream.title", "标题" },
        { "stream.embedded", "内嵌标题" },
        { "stream.range", "动态范围" },
        { "stream.profile", "编码配置" },
        { "stream.level", "编码等级" },
        { "stream.aspect", "宽高比" },
        { "stream.interlaced", "隔行扫描" },
        { "stream.primaries", "色彩原色" },
        { "stream.space", "色彩空间" },
        { "stream.transfer", "传递函数" },
        { "stream.depth", "位深" },
        { "stream.pixel", "像素格式" },
        { "stream.layout", "声道布局" },
        { "stream.channels", "声道数" },
        { "stream.sampleRate", "采样率" },
        { "stream.external", "外部音轨" },
        { "stream.yes", "是" },
        { "stream.no", "否" },
        {"details.rating", "社区评分"},
        {"details.director", "导演"},
        {"details.cast", "主演"},
        {"details.expand", "展开简介"},
        {"details.collapse", "收起简介"},
        {"details.restart", "从头播放"},
        {"details.favorite", "加入收藏"},
        {"details.unfavorite", "取消收藏"},
        {"details.watched", "标记已看"},
        {"details.unwatched", "标记未看"},
        {"details.watchedSeries", "整部剧标记已看"},
        {"details.unwatchedSeries", "整部剧标记未看"},
        {"details.left", "剩余 %1"},
        {"details.seriesCount", "已看 %1 / %2 集"},
        {"details.seasonCount", "本季已看 %1 / %2 集"},
        { QStringLiteral("details.noCast"), QStringLiteral("暂无演职人员信息") },
        { QStringLiteral("player.subtitles"), QStringLiteral("字幕") },
        { QStringLiteral("player.loadSubtitle"), QStringLiteral("加载外挂字幕") },
        { QStringLiteral("player.selectSubtitleFile"), QStringLiteral("选择字幕文件") },
        { QStringLiteral("player.subtitleFiles"), QStringLiteral("字幕文件") },
        { QStringLiteral("player.allFiles"), QStringLiteral("所有文件") },
        { QStringLiteral("player.noSubtitles"), QStringLiteral("无字幕") },
        { QStringLiteral("player.subtitleOff"), QStringLiteral("关闭") },
        { QStringLiteral("player.audio"), QStringLiteral("音轨") },
        { QStringLiteral("player.tracks"), QStringLiteral("条轨道") },
        { QStringLiteral("player.noAudioTracks"), QStringLiteral("无音轨") },
        { QStringLiteral("player.speed"), QStringLiteral("倍速") },
        { QStringLiteral("player.current"), QStringLiteral("当前") },
        { QStringLiteral("player.currentSpeed"), QStringLiteral("当前倍速") },
        { QStringLiteral("player.volume"), QStringLiteral("音量") },
        { QStringLiteral("player.loading"), QStringLiteral("正在加载视频") },
        { QStringLiteral("player.buffering"), QStringLiteral("正在缓冲") },
        { QStringLiteral("player.seeking"), QStringLiteral("正在定位") },
        { QStringLiteral("player.networkHint"), QStringLiteral("正在等待视频流") },
        { QStringLiteral("settings.title"), QStringLiteral("设置") },
        { QStringLiteral("settings.subtitle"), QStringLiteral("外观、语言和桌面行为") },
        { QStringLiteral("settings.category.general"), QStringLiteral("通用") },
        { QStringLiteral("settings.appearance"), QStringLiteral("外观") },
        { QStringLiteral("settings.theme"), QStringLiteral("主题") },
        { QStringLiteral("settings.language"), QStringLiteral("语言") },
        { QStringLiteral("settings.embyHomeLayout"), QStringLiteral("Emby 首页样式") },
        { QStringLiteral("settings.jellyfinHomeLayout"), QStringLiteral("Jellyfin 首页样式") },
        { QStringLiteral("settings.playerLayout"), QStringLiteral("播放器样式") },
        { QStringLiteral("settings.videoOutputBackend"), QStringLiteral("视频输出后端") },
        { QStringLiteral("option.videoOutputAuto"), QStringLiteral("自动（按本机实测选择）") },
        { QStringLiteral("option.videoOutputVulkan"), QStringLiteral("优先使用 Vulkan") },
        { QStringLiteral("player.videoOutputSwitched"), QStringLiteral("检测到画面持续掉帧，已自动切换到 %1 并从当前位置继续播放。") },
        { QStringLiteral("player.videoOutputRestored"), QStringLiteral("另一种渲染方式并没有更流畅，已切回 %1。") },
        { QStringLiteral("settings.serviceCardSize"), QStringLiteral("服务卡片大小") },
        { QStringLiteral("settings.pageTransitions"), QStringLiteral("页面切换动画") },
        { QStringLiteral("settings.interfaceFont"), QStringLiteral("界面字体") },
        { QStringLiteral("option.systemFont"), QStringLiteral("系统默认") },
        { QStringLiteral("settings.recommendations"), QStringLiteral("Emby 推荐") },
        { QStringLiteral("settings.embyRecommendationRefresh"), QStringLiteral("推荐更新") },
        { QStringLiteral("settings.embyRecommendationFilter"), QStringLiteral("排除的剧集类型") },
        { QStringLiteral("settings.history"), QStringLiteral("历史记录") },
        { QStringLiteral("settings.historyRetention"), QStringLiteral("历史保留时间") },
        { QStringLiteral("settings.updates"), QStringLiteral("更新") },
        { QStringLiteral("settings.tsslBackup"), QStringLiteral("TSSL 备份") },
        { QStringLiteral("tsslBackup.format"), QStringLiteral("备份格式") },
        { QStringLiteral("tsslBackup.formatZip"), QStringLiteral("ZIP 压缩包（推荐）") },
        { QStringLiteral("tsslBackup.formatFiles"), QStringLiteral("独立 TSSL 文件（旧格式）") },
        { QStringLiteral("tsslBackup.target"), QStringLiteral("备份目标") },
        { QStringLiteral("tsslBackup.none"), QStringLiteral("未配置") },
        { QStringLiteral("tsslBackup.local"), QStringLiteral("本地文件夹") },
        { QStringLiteral("tsslBackup.webdav"), QStringLiteral("WebDAV") },
        { QStringLiteral("tsslBackup.s3"), QStringLiteral("S3") },
        { QStringLiteral("tsslBackup.localPath"), QStringLiteral("本地备份目录") },
        { QStringLiteral("tsslBackup.choosePath"), QStringLiteral("选择文件夹") },
        { QStringLiteral("tsslBackup.webDavService"), QStringLiteral("WebDAV 服务") },
        { QStringLiteral("tsslBackup.remotePath"), QStringLiteral("远程目录") },
        { QStringLiteral("tsslBackup.endpoint"), QStringLiteral("S3 端点") },
        { QStringLiteral("tsslBackup.bucket"), QStringLiteral("S3 存储桶") },
        { QStringLiteral("tsslBackup.region"), QStringLiteral("S3 区域") },
        { QStringLiteral("tsslBackup.prefix"), QStringLiteral("对象前缀") },
        { QStringLiteral("tsslBackup.accessKey"), QStringLiteral("访问密钥") },
        { QStringLiteral("tsslBackup.secret"), QStringLiteral("秘密密钥") },
        { QStringLiteral("tsslBackup.secretConfigured"), QStringLiteral("秘密密钥已保存") },
        { QStringLiteral("tsslBackup.secretPlaceholder"), QStringLiteral("输入秘密密钥") },
        { QStringLiteral("tsslBackup.saveSecret"), QStringLiteral("保存密钥") },
        { QStringLiteral("tsslBackup.backup"), QStringLiteral("立即备份 TSSL") },
        { QStringLiteral("tsslBackup.restore"), QStringLiteral("恢复备份") },
        { QStringLiteral("tsslBackup.cancel"), QStringLiteral("取消") },
        { QStringLiteral("tsslBackup.inProgress"), QStringLiteral("正在处理……") },
        { QStringLiteral("tsslBackup.statusPreparing"), QStringLiteral("正在准备 %1 个 TSSL 包……") },
        { QStringLiteral("tsslBackup.statusScanning"), QStringLiteral("正在检查需要备份的 TSSL 包……") },
        { QStringLiteral("tsslBackup.statusProgress"), QStringLiteral("正在上传 %1/%2 个备份文件……") },
        { QStringLiteral("tsslBackup.statusCompressing"), QStringLiteral("正在压缩 %1/%2 个 TSSL 包……") },
        { QStringLiteral("tsslBackup.statusExtracting"), QStringLiteral("正在解压并校验 %1/%2 个 TSSL 包……") },
        { QStringLiteral("tsslBackup.statusImporting"), QStringLiteral("正在导入 %1/%2 个 TSSL 包……") },
        { QStringLiteral("tsslBackup.statusCopyProgress"), QStringLiteral("正在保存 %1/%2 个备份文件到本地文件夹……") },
        { QStringLiteral("tsslBackup.statusLocalPreparing"), QStringLiteral("正在查找本地文件夹中的 TSSL 备份……") },
        { QStringLiteral("tsslBackup.statusDone"), QStringLiteral("已备份 %1 个 TSSL 包") },
        { QStringLiteral("tsslBackup.statusLocalDone"), QStringLiteral("已备份 %1 个 TSSL 包到本地文件夹") },
        { QStringLiteral("tsslBackup.statusCopying"), QStringLiteral("正在复制 %1 个 TSSL 包到本地文件夹……") },
        { QStringLiteral("tsslBackup.statusRestoring"), QStringLiteral("正在处理 %1 个备份文件以恢复 TSSL……") },
        { QStringLiteral("tsslBackup.statusRemotePreparing"), QStringLiteral("正在查找远程目标中的 TSSL 备份……") },
        { QStringLiteral("tsslBackup.statusDownloading"), QStringLiteral("正在下载 %1/%2 个 TSSL 备份……") },
        { QStringLiteral("tsslBackup.statusRestoreCanceled"), QStringLiteral("已取消 TSSL 备份恢复") },
        { QStringLiteral("tsslBackup.statusCanceled"), QStringLiteral("已取消 TSSL 备份") },
        { QStringLiteral("tsslBackup.statusRestoreDone"), QStringLiteral("已恢复 %1 个 TSSL 包（%2 个已存在，%3 个失败）") },
        { QStringLiteral("tsslBackup.noLocalPath"), QStringLiteral("请先选择本地备份文件夹") },
        { QStringLiteral("tsslBackup.invalidLocalPath"), QStringLiteral("本地备份文件夹不可用或不可写") },
        { QStringLiteral("tsslBackup.noBackupFiles"), QStringLiteral("本地文件夹中未找到 TSSL 备份") },
        { QStringLiteral("tsslBackup.noRemoteFiles"), QStringLiteral("远程目标中未找到 TSSL 备份") },
        { QStringLiteral("tsslBackup.statusFailed"), QStringLiteral("TSSL 备份失败") },
        { QStringLiteral("tsslBackup.statusCanceling"), QStringLiteral("正在取消 TSSL 操作……") },
        { QStringLiteral("tsslBackup.noTarget"), QStringLiteral("请先选择备份目标") },
        { QStringLiteral("tsslBackup.noWebDavService"), QStringLiteral("请选择可用的 WebDAV 服务") },
        { QStringLiteral("tsslBackup.webDavPasswordRequired"), QStringLiteral("请先保存 WebDAV 密码") },
        { QStringLiteral("tsslBackup.s3SecretRequired"), QStringLiteral("请先保存 S3 秘密密钥") },
        { QStringLiteral("tsslBackup.noPackages"), QStringLiteral("没有可备份的有效 TSSL 包") },
        { QStringLiteral("updates.currentVersion"), QStringLiteral("当前版本") },
        { QStringLiteral("updates.channel"), QStringLiteral("更新通道") },
        { QStringLiteral("updates.stable"), QStringLiteral("稳定版") },
        { QStringLiteral("updates.beta"), QStringLiteral("测试版") },
        { QStringLiteral("updates.alpha"), QStringLiteral("预览版") },
        { QStringLiteral("updates.automatic"), QStringLiteral("每天自动检查一次") },
        { QStringLiteral("updates.status"), QStringLiteral("检查状态") },
        { QStringLiteral("updates.notChecked"), QStringLiteral("尚未检查") },
        { QStringLiteral("updates.check"), QStringLiteral("立即检查") },
        { QStringLiteral("updates.checking"), QStringLiteral("检查中...") },
        { QStringLiteral("updates.cancel"), QStringLiteral("取消") },
        { QStringLiteral("updates.latest"), QStringLiteral("可用更新") },
        { QStringLiteral("recommendations.dailyRefresh"), QStringLiteral("每天自动更新一次") },
        { QStringLiteral("recommendations.manualRefresh"), QStringLiteral("立即刷新") },
        { QStringLiteral("recommendations.refreshing"), QStringLiteral("正在刷新推荐…") },
        { QStringLiteral("recommendations.refreshQueued"), QStringLiteral("将在下次进入 Emby 服务时刷新") },
        { QStringLiteral("recommendations.refreshFailed"), QStringLiteral("刷新失败，已保留原有推荐") },
        { QStringLiteral("recommendations.lastUpdated"), QStringLiteral("上次更新：%1") },
        { QStringLiteral("recommendations.genreLoading"), QStringLiteral("正在加载剧集类型…") },
        { QStringLiteral("recommendations.genreUnavailable"), QStringLiteral("进入一次 Emby 服务后即可选择类型") },
        { QStringLiteral("settings.desktop"), QStringLiteral("桌面") },
        { QStringLiteral("settings.minimizeToTray"), QStringLiteral("最小化到托盘") },
        { QStringLiteral("option.system"), QStringLiteral("跟随系统") },
        { QStringLiteral("option.dark"), QStringLiteral("暗黑") },
        { QStringLiteral("option.light"), QStringLiteral("白色") },
        { QStringLiteral("option.zh"), QStringLiteral("简体中文") },
        { QStringLiteral("option.en"), QStringLiteral("English") },
        { QStringLiteral("option.homeTrendy"), QStringLiteral("新潮") },
        { QStringLiteral("option.homeTraditional"), QStringLiteral("传统") },
        { QStringLiteral("option.playerTrendy"), QStringLiteral("新潮") },
        { QStringLiteral("option.playerTraditional"), QStringLiteral("传统") },
        { QStringLiteral("player.info"), QStringLiteral("视频信息") },
        { QStringLiteral("player.videoInfo"), QStringLiteral("视频信息") },
        { QStringLiteral("player.resolution"), QStringLiteral("分辨率") },
        { QStringLiteral("player.codec"), QStringLiteral("编码格式") },
        { QStringLiteral("player.sourceFrameRate"), QStringLiteral("源帧率") },
        { QStringLiteral("player.frameRate"), QStringLiteral("帧率") },
        { QStringLiteral("player.networkSpeed"), QStringLiteral("实时网速") },
        { QStringLiteral("player.networkSpeedShort"), QStringLiteral("网速") },
        { QStringLiteral("player.bitrate"), QStringLiteral("码率") },
        { QStringLiteral("player.cacheDuration"), QStringLiteral("已缓存") },
        { QStringLiteral("player.cacheShort"), QStringLiteral("缓存") },
        { QStringLiteral("player.infoHint"), QStringLiteral("根据 mpv 播放与缓存状态自动检测") },
        { QStringLiteral("player.settings"), QStringLiteral("设置") },
        { QStringLiteral("player.settingsTitle"), QStringLiteral("播放器设置") },
        { QStringLiteral("player.settingsHint"), QStringLiteral("常用播放选项与右上角实时显示") },
        { QStringLiteral("player.hudMetricsSection"), QStringLiteral("右上角显示内容") },
        { QStringLiteral("player.hudMetricsHint"), QStringLiteral("可多选，全部取消时自动隐藏") },
        { QStringLiteral("player.hudMetricFps"), QStringLiteral("FPS") },
        { QStringLiteral("player.hudMetricNetwork"), QStringLiteral("网速") },
        { QStringLiteral("player.hudMetricCpu"), QStringLiteral("CPU 占用") },
        { QStringLiteral("player.hudMetricGpu"), QStringLiteral("GPU 占用") },
        { QStringLiteral("player.hudMetricCache"), QStringLiteral("已缓存时间") },
        { QStringLiteral("player.hudMetricBitrate"), QStringLiteral("视频码率") },
        { QStringLiteral("player.hudMetricClock"), QStringLiteral("当前时间") },
        { QStringLiteral("player.hudMetricsReset"), QStringLiteral("恢复默认") },
        { QStringLiteral("player.hudAlwaysVisible"), QStringLiteral("常驻显示右上角信息") },
        { QStringLiteral("player.hudAlwaysVisibleHint"), QStringLiteral("控制栏隐藏后仍保持显示") },
        { QStringLiteral("player.lockControls"), QStringLiteral("锁定播放器控件") },
        { QStringLiteral("player.unlockControls"), QStringLiteral("解锁播放器控件") },
        { QStringLiteral("player.playbackSection"), QStringLiteral("画面与播放") },
        { QStringLiteral("player.aspectMode"), QStringLiteral("画面比例") },
        { QStringLiteral("player.aspectFit"), QStringLiteral("适应") },
        { QStringLiteral("player.aspectFill"), QStringLiteral("铺满") },
        { QStringLiteral("player.hardwareDecoding"), QStringLiteral("硬件解码") },
        { QStringLiteral("player.smoothInterpolation"), QStringLiteral("平滑补帧") },
        { QStringLiteral("player.loopFile"), QStringLiteral("单集循环") },
        { QStringLiteral("player.syncSection"), QStringLiteral("字幕与音频同步") },
        { QStringLiteral("player.subtitleScale"), QStringLiteral("字幕大小") },
        { QStringLiteral("player.subtitleDelay"), QStringLiteral("字幕延迟") },
        { QStringLiteral("player.audioDelay"), QStringLiteral("音频延迟") },
        { QStringLiteral("player.interfaceSection"), QStringLiteral("控制栏与渲染") },
        { QStringLiteral("player.showRemainingTime"), QStringLiteral("显示剩余时间") },
        { QStringLiteral("player.nextPlaybackHint"), QStringLiteral("下次播放生效") },
        { QStringLiteral("player.cpuUsage"), QStringLiteral("CPU 占用") },
        { QStringLiteral("player.gpuUsage"), QStringLiteral("GPU 占用") },
    };
    return texts;
}

const QHash<QString, QString>& iptvChineseTexts()
{
    static const QHash<QString, QString> texts {
        { QStringLiteral("iptv.selectFile"), QStringLiteral("选择 IPTV 播放列表") },
        { QStringLiteral("iptv.filePlaceholder"), QStringLiteral("M3U 或 M3U8 播放列表文件") },
        { QStringLiteral("iptv.chooseFile"), QStringLiteral("选择文件") },
        { QStringLiteral("iptv.playlist"), QStringLiteral("播放列表") },
        { QStringLiteral("iptv.localFile"), QStringLiteral("本地文件") },
        { QStringLiteral("iptv.title"), QStringLiteral("IPTV 频道") },
        { QStringLiteral("iptv.channels"), QStringLiteral("个频道") },
        { QStringLiteral("iptv.playerChannels"), QStringLiteral("频道") },
        { QStringLiteral("iptv.nowPlaying"), QStringLiteral("播放中") },
        { QStringLiteral("iptv.search"), QStringLiteral("搜索频道") },
        { QStringLiteral("iptv.allGroups"), QStringLiteral("全部") },
        { QStringLiteral("iptv.noChannels"), QStringLiteral("没有找到频道") },
        { QStringLiteral("iptv.streamCount"), QStringLiteral("%1 个播放源") },
        { QStringLiteral("settings.iptv"), QStringLiteral("IPTV") },
        { QStringLiteral("settings.iptvStreamPreference"), QStringLiteral("IPTV 播放线路偏好") },
        { QStringLiteral("iptv.preferenceQuality"), QStringLiteral("高画质优先") },
        { QStringLiteral("iptv.playbackStreams"), QStringLiteral("播放线路") },
        { QStringLiteral("iptv.routeLabel"), QStringLiteral("线路 %1") },
        { QStringLiteral("iptv.probe.waiting"), QStringLiteral("等待探测") },
        { QStringLiteral("iptv.probe.running"), QStringLiteral("正在探测分辨率…") },
        { QStringLiteral("iptv.probe.timeout"), QStringLiteral("探测超时，可稍后重新打开重试") },
        { QStringLiteral("iptv.probe.unavailable"), QStringLiteral("连接失败") },
        { QStringLiteral("iptv.probe.unsupported"), QStringLiteral("此协议需播放后识别画质") },
        { QStringLiteral("iptv.probe.encrypted"), QStringLiteral("加密流，需播放后识别画质") },
        { QStringLiteral("iptv.probe.tool-missing"), QStringLiteral("需安装 FFprobe 才能探测分辨率") },
        { QStringLiteral("iptv.probe.tool-error"), QStringLiteral("媒体探测工具启动失败") },
        { QStringLiteral("iptv.probe.sample-incomplete"), QStringLiteral("样本中未读取到视频分辨率") },
        { QStringLiteral("iptv.probe.audio-only"), QStringLiteral("音频流，无视频分辨率") },
        { QStringLiteral("iptv.probe.range-unsupported"), QStringLiteral("服务器不支持所需的分段读取") },
        { QStringLiteral("iptv.probe.probe-limit"), QStringLiteral("已达到本次探测资源上限") },
        { QStringLiteral("iptv.routeUnavailable"), QStringLiteral("暂不可用") },
        { QStringLiteral("iptv.allStreamsFailed"), QStringLiteral("当前频道的所有播放线路均失败，请选择线路重试。") },
        { QStringLiteral("iptv.preferenceDataSaver"), QStringLiteral("省流优先") },
    };
    return texts;
}

const QHash<QString, QString>& webDavChineseTexts()
{
    static const QHash<QString, QString> texts {
        { QStringLiteral("action.upload"), QStringLiteral("上传") },
        { QStringLiteral("action.uploadFolder"), QStringLiteral("上传文件夹") },
        { QStringLiteral("action.download"), QStringLiteral("下载") },
        { QStringLiteral("action.transfers"), QStringLiteral("传输任务") },
        { QStringLiteral("action.choose"), QStringLiteral("选择") },
        { QStringLiteral("webdav.title"), QStringLiteral("WebDAV 文件") },
        { QStringLiteral("webdav.newFolder"), QStringLiteral("新建文件夹") },
        { QStringLiteral("webdav.folderName"), QStringLiteral("文件夹名称") },
        { QStringLiteral("webdav.createFolder"), QStringLiteral("创建") },
        { QStringLiteral("webdav.creatingFolder"), QStringLiteral("正在创建……") },
        { QStringLiteral("webdav.invalidFolderName"), QStringLiteral("请输入文件夹名称，不能包含 /、\\、控制字符，也不能使用 . 或 ..") },
        { QStringLiteral("webdav.folderExists"), QStringLiteral("同名文件或文件夹已存在，或服务器不允许创建文件夹（HTTP 405）") },
        { QStringLiteral("webdav.empty"), QStringLiteral("当前文件夹为空") },
        { QStringLiteral("webdav.videoEmpty"), QStringLiteral("当前文件夹中没有视频文件") },
        { QStringLiteral("webdav.audioEmpty"), QStringLiteral("当前文件夹中没有音频文件") },
        { QStringLiteral("webdav.displayMode"), QStringLiteral("显示模式") },
        { QStringLiteral("webdav.showM3u8sIdentifier"), QStringLiteral("显示 M3U8S 识别码") },
        { QStringLiteral("webdav.showM3u8sSourceFileName"), QStringLiteral("显示原始文件名") },
        { QStringLiteral("webdav.originalFileName"), QStringLiteral("原文件名") },
        { QStringLiteral("webdav.modeDefault"), QStringLiteral("默认") },
        { QStringLiteral("webdav.modeVideo"), QStringLiteral("视频") },
        { QStringLiteral("webdav.modeAudio"), QStringLiteral("音频") },
        { QStringLiteral("webdav.videoModeHint"), QStringLiteral("仅显示当前文件夹中的视频") },
        { QStringLiteral("webdav.audioModeHint"), QStringLiteral("播放当前文件夹中的音频") },
        { QStringLiteral("webdav.repeatOff"), QStringLiteral("顺序播放") },
        { QStringLiteral("webdav.repeatOne"), QStringLiteral("单曲循环") },
        { QStringLiteral("webdav.repeatAll"), QStringLiteral("列表循环") },
        { QStringLiteral("webdav.openAudioPlayer"), QStringLiteral("打开音频播放器") },
        { QStringLiteral("webdav.folder"), QStringLiteral("文件夹") },
        { QStringLiteral("webdav.video"), QStringLiteral("视频") },
        { QStringLiteral("webdav.audio"), QStringLiteral("音频") },
        { QStringLiteral("webdav.loadingFolder"), QStringLiteral("正在加载文件夹...") },
        { QStringLiteral("webdav.loadingHint"), QStringLiteral("正在读取远程目录") },
        { QStringLiteral("webdav.preparingPlayback"), QStringLiteral("正在准备播放…") },
        { QStringLiteral("webdav.preparingHint"), QStringLiteral("正在解析视频流信息") },
        { QStringLiteral("webdav.defaultDownload"), QStringLiteral("默认下载文件夹") },
        { QStringLiteral("webdav.noDownloadFolder"), QStringLiteral("每次询问") },
        { QStringLiteral("webdav.spaceWarningTitle"), QStringLiteral("存储空间检查") },
        { QStringLiteral("webdav.spaceWarning"), QStringLiteral("下载大小为 %1，可用磁盘空间为 %2。仍要继续吗？") },
        { QStringLiteral("webdav.unknownSizeWarning"), QStringLiteral("无法确认下载总大小。仍要继续吗？") },
        { QStringLiteral("webdav.tsslRestore"), QStringLiteral("恢复 TSSL") },
        { QStringLiteral("webdav.tsslExport"), QStringLiteral("导出 TSSL") },
        { QStringLiteral("webdav.tsslRestored"), QStringLiteral("TSSL 已恢复到本机存储") },
        { QStringLiteral("webdav.tsslExported"), QStringLiteral("TSSL 导出完成") },
        { QStringLiteral("webdav.tsslAlreadyExists"), QStringLiteral("该TSSL已存在") },
        { QStringLiteral("webdav.library"), QStringLiteral("资料库") },
        { QStringLiteral("webdav.sectionAll"), QStringLiteral("全部文件") },
        { QStringLiteral("webdav.sectionVideo"), QStringLiteral("视频") },
        { QStringLiteral("webdav.sectionAudio"), QStringLiteral("音乐") },
        { QStringLiteral("webdav.sectionFavorites"), QStringLiteral("收藏夹") },
        { QStringLiteral("webdav.sectionRecent"), QStringLiteral("最近访问") },
        { QStringLiteral("webdav.storageSpace"), QStringLiteral("存储空间") },
        { QStringLiteral("webdav.storageUsed"), QStringLiteral("已用 %1 / %2") },
        { QStringLiteral("webdav.storageAvailable"), QStringLiteral("可用 %1") },
        { QStringLiteral("webdav.searchPlaceholder"), QStringLiteral("搜索当前目录…") },
        { QStringLiteral("webdav.pathPlaceholder"), QStringLiteral("输入目录路径…") },
        { QStringLiteral("webdav.sort"), QStringLiteral("排序") },
        { QStringLiteral("webdav.sortName"), QStringLiteral("名称") },
        { QStringLiteral("webdav.sortModified"), QStringLiteral("修改时间") },
        { QStringLiteral("webdav.sortSize"), QStringLiteral("大小") },
        { QStringLiteral("webdav.sortType"), QStringLiteral("类型") },
        { QStringLiteral("webdav.sortAsc"), QStringLiteral("升序") },
        { QStringLiteral("webdav.sortDesc"), QStringLiteral("降序") },
        { QStringLiteral("webdav.layoutList"), QStringLiteral("列表") },
        { QStringLiteral("webdav.layoutGrid"), QStringLiteral("网格") },
        { QStringLiteral("webdav.densityStandard"), QStringLiteral("标准行高") },
        { QStringLiteral("webdav.densityCompact"), QStringLiteral("紧凑行高") },
        { QStringLiteral("webdav.moreActions"), QStringLiteral("更多操作") },
        { QStringLiteral("webdav.colName"), QStringLiteral("名称") },
        { QStringLiteral("webdav.colModified"), QStringLiteral("修改时间") },
        { QStringLiteral("webdav.colSize"), QStringLiteral("大小") },
        { QStringLiteral("webdav.colType"), QStringLiteral("类型") },
        { QStringLiteral("webdav.colActions"), QStringLiteral("操作") },
        { QStringLiteral("webdav.typeSubtitle"), QStringLiteral("字幕") },
        { QStringLiteral("webdav.typeImage"), QStringLiteral("图片") },
        { QStringLiteral("webdav.typeFile"), QStringLiteral("文件") },
        { QStringLiteral("webdav.typeEncrypted"), QStringLiteral("加密视频") },
        { QStringLiteral("webdav.foldersHeading"), QStringLiteral("文件夹") },
        { QStringLiteral("webdav.videosHeading"), QStringLiteral("视频") },
        { QStringLiteral("webdav.tracksHeading"), QStringLiteral("歌曲") },
        { QStringLiteral("webdav.continueWatching"), QStringLiteral("继续观看") },
        { QStringLiteral("webdav.remainingTime"), QStringLiteral("剩余 %1") },
        { QStringLiteral("webdav.playAll"), QStringLiteral("播放全部") },
        { QStringLiteral("webdav.shufflePlay"), QStringLiteral("随机播放") },
        { QStringLiteral("webdav.nowPlaying"), QStringLiteral("正在播放") },
        { QStringLiteral("webdav.details"), QStringLiteral("文件详情") },
        { QStringLiteral("webdav.open"), QStringLiteral("打开") },
        { QStringLiteral("webdav.play"), QStringLiteral("播放") },
        { QStringLiteral("webdav.resume"), QStringLiteral("继续播放") },
        { QStringLiteral("webdav.favorite"), QStringLiteral("加入收藏") },
        { QStringLiteral("webdav.unfavorite"), QStringLiteral("取消收藏") },
        { QStringLiteral("webdav.copyIdentifier"), QStringLiteral("复制识别码") },
        { QStringLiteral("webdav.copied"), QStringLiteral("已复制") },
        { QStringLiteral("webdav.path"), QStringLiteral("路径") },
        { QStringLiteral("webdav.storageFileName"), QStringLiteral("存储文件名") },
        { QStringLiteral("webdav.progress"), QStringLiteral("播放进度") },
        { QStringLiteral("webdav.mediaInfo"), QStringLiteral("媒体信息") },
        { QStringLiteral("webdav.mediaInfoLoading"), QStringLiteral("正在读取媒体信息…") },
        { QStringLiteral("webdav.bitrate"), QStringLiteral("码率") },
        { QStringLiteral("webdav.tracks"), QStringLiteral("轨道") },
        { QStringLiteral("webdav.audioTracks"), QStringLiteral("音频") },
        { QStringLiteral("webdav.subtitleTracks"), QStringLiteral("字幕") },
        { QStringLiteral("webdav.completed"), QStringLiteral("已看完") },
        { QStringLiteral("webdav.searchEmpty"), QStringLiteral("未找到匹配“%1”的文件") },
        { QStringLiteral("webdav.clearSearch"), QStringLiteral("清除搜索") },
        { QStringLiteral("webdav.retry"), QStringLiteral("重试") },
        { QStringLiteral("webdav.goBack"), QStringLiteral("返回") },
        { QStringLiteral("webdav.goForward"), QStringLiteral("前进") },
        { QStringLiteral("webdav.favoritesEmpty"), QStringLiteral("暂无收藏的文件或目录") },
        { QStringLiteral("webdav.recentEmpty"), QStringLiteral("暂无最近访问记录") },
        { QStringLiteral("webdav.clearRecent"), QStringLiteral("清空最近访问") },
        { QStringLiteral("webdav.removeEntry"), QStringLiteral("移除") },
        { QStringLiteral("webdav.uploadMenu"), QStringLiteral("上传") },
        { QStringLiteral("webdav.uploadFiles"), QStringLiteral("上传文件") },
        { QStringLiteral("webdav.uploadFolder"), QStringLiteral("上传文件夹") },
        { QStringLiteral("webdav.editPath"), QStringLiteral("编辑路径") },
        { QStringLiteral("webdav.accountPrefix"), QStringLiteral("WebDAV") },
    };
    return texts;
}

const QHash<QString, QString>& transferChineseTexts()
{
    static const QHash<QString, QString> texts {
        { QStringLiteral("transfers.title"), QStringLiteral("传输任务") },
        { QStringLiteral("transfers.subtitle"), QStringLiteral("下载队列与最近传输记录") },
        { QStringLiteral("transfers.detailsSubtitle"), QStringLiteral("查看本次下载中每个文件的进度") },
        { QStringLiteral("transfers.empty"), QStringLiteral("暂无传输任务") },
        { QStringLiteral("transfers.emptyHint"), QStringLiteral("下载和上传任务会显示在这里") },
        { QStringLiteral("transfers.emptyDetails"), QStringLiteral("本次下载没有文件任务") },
        { QStringLiteral("transfers.emptyFiltered"), QStringLiteral("当前状态下没有文件") },
        { QStringLiteral("transfers.emptyFilteredHint"), QStringLiteral("本次下载没有处于所选状态的文件") },
        { QStringLiteral("transfers.filterAll"), QStringLiteral("全部") },
        { QStringLiteral("transfers.filterIncomplete"), QStringLiteral("未完成") },
        { QStringLiteral("transfers.filterCompleted"), QStringLiteral("已完成") },
        { QStringLiteral("transfers.filterFailed"), QStringLiteral("失败") },
        { QStringLiteral("transfers.filterCanceled"), QStringLiteral("已取消") },
        { QStringLiteral("transfers.files"), QStringLiteral("个文件") },
        { QStringLiteral("transfers.pending"), QStringLiteral("待完成") },
        { QStringLiteral("transfers.completed"), QStringLiteral("已完成") },
        { QStringLiteral("transfers.failed"), QStringLiteral("失败 / 已取消") },
        { QStringLiteral("transfers.speed"), QStringLiteral("当前速度") },
        { QStringLiteral("transfers.averageSpeed"), QStringLiteral("平均速度") },
        { QStringLiteral("transfers.downloadRate"), QStringLiteral("下载") },
        { QStringLiteral("transfers.uploadRate"), QStringLiteral("上传") },
        { QStringLiteral("transfers.remainingDownload"), QStringLiteral("剩余下载量") },
        { QStringLiteral("transfers.remainingUpload"), QStringLiteral("剩余上传量") },
        { QStringLiteral("transfers.remainingSwitchHint"), QStringLiteral("点击切换剩余下载量 / 剩余上传量") },
        { QStringLiteral("transfers.detailWaiting"), QStringLiteral("等待中") },
        { QStringLiteral("transfers.detailRunning"), QStringLiteral("传输中") },
        { QStringLiteral("transfers.detailPaused"), QStringLiteral("已暂停") },
        { QStringLiteral("transfers.detailCanceled"), QStringLiteral("已取消") },
        { QStringLiteral("transfers.retryAttempt"), QStringLiteral("第 %1/%2 次重试") },
        { QStringLiteral("transfers.retryingIn"), QStringLiteral("%1 秒后重试（第 %2/%3 次）：%4") },
        { QStringLiteral("transfers.filesProgress"), QStringLiteral("%1 / %2 个文件") },
        { QStringLiteral("transfers.unknown"), QStringLiteral("计算中") },
        { QStringLiteral("transfers.finishAt"), QStringLiteral("预计 %1 完成") },
        { QStringLiteral("transfers.openDetails"), QStringLiteral("查看文件进度") },
        { QStringLiteral("transfers.clearFinished"), QStringLiteral("清除已结束") },
        { QStringLiteral("transfers.statusQueued"), QStringLiteral("等待中") },
        { QStringLiteral("transfers.statusRunning"), QStringLiteral("传输中") },
        { QStringLiteral("transfers.statusUploading"), QStringLiteral("上传中") },
        { QStringLiteral("transfers.statusCreatingFolder"), QStringLiteral("创建文件夹") },
        { QStringLiteral("transfers.statusPaused"), QStringLiteral("已暂停") },
        { QStringLiteral("transfers.statusRetrying"), QStringLiteral("重试中") },
        { QStringLiteral("transfers.statusDone"), QStringLiteral("已完成") },
        { QStringLiteral("transfers.statusFailed"), QStringLiteral("失败") },
        { QStringLiteral("transfers.statusCanceled"), QStringLiteral("已取消") },
        { QStringLiteral("transfers.pause"), QStringLiteral("暂停") },
        { QStringLiteral("transfers.resume"), QStringLiteral("继续") },
        { QStringLiteral("transfers.pauseUpload"), QStringLiteral("暂停上传") },
        { QStringLiteral("transfers.resumeUpload"), QStringLiteral("继续上传") },
        { QStringLiteral("transfers.retryTask"), QStringLiteral("重试所有失败或已取消文件") },
        { QStringLiteral("transfers.retryFile"), QStringLiteral("重试此文件") },
        { QStringLiteral("transfers.retryUpload"), QStringLiteral("重新上传此文件") },
        { QStringLiteral("transfers.cancelTask"), QStringLiteral("取消任务并删除本地文件") },
        { QStringLiteral("transfers.cancelFile"), QStringLiteral("取消此文件并删除本地文件") },
        { QStringLiteral("transfers.cancelUpload"), QStringLiteral("取消上传并保留本地文件") },
    };
    return texts;
}

const QHash<QString, QString>& historyChineseTexts()
{
    static const QHash<QString, QString> texts {
        { QStringLiteral("nav.history"), QStringLiteral("历史统计") },
        { QStringLiteral("history.title"), QStringLiteral("历史统计") },
        { QStringLiteral("history.subtitle"), QStringLiteral("过去 %1 天的观看时长与网络流量") },
        { QStringLiteral("history.allStates"), QStringLiteral("全部状态") },
        { QStringLiteral("history.noProgress"), QStringLiteral("无进度") },
        { QStringLiteral("history.allDates"), QStringLiteral("全部时间") },
        { QStringLiteral("history.daysRange"), QStringLiteral("近 %1 天") },
        { QStringLiteral("history.custom"), QStringLiteral("自定义日期") },
        { QStringLiteral("history.dateError"), QStringLiteral("请输入有效日期，起始日不能晚于结束日，结束日不能晚于今天。") },
        { QStringLiteral("history.from"), QStringLiteral("起始日期") },
        { QStringLiteral("history.through"), QStringLiteral("结束日期") },
        { QStringLiteral("history.apply"), QStringLiteral("应用") },
        { QStringLiteral("history.reset"), QStringLiteral("清除筛选") },
        { QStringLiteral("history.noMatches"), QStringLiteral("没有符合条件的记录") },
        { QStringLiteral("history.heat"), QStringLiteral("观看热力图") },
        { QStringLiteral("history.share"), QStringLiteral("来源占比") },
        { QStringLiteral("history.timeOfDay"), QStringLiteral("观看时段分布") },
        { QStringLiteral("history.compare"), QStringLiteral("近 7 日与前 7 日对比") },
        { QStringLiteral("history.untracked"), QStringLiteral("时段数据从本次更新起累计") },
        { QStringLiteral("history.insufficient"), QStringLiteral("保留至少 14 天记录后可对比完整周期") },
        { QStringLiteral("history.new"), QStringLiteral("新增") },
        { QStringLiteral("history.noWatch"), QStringLiteral("暂无观看时长") },
        { QStringLiteral("history.weekdays"), QStringLiteral("周日,周一,周二,周三,周四,周五,周六") },
        { QStringLiteral("history.months"), QStringLiteral("1 月,2 月,3 月,4 月,5 月,6 月,7 月,8 月,9 月,10 月,11 月,12 月") },
        { QStringLiteral("history.calendarActive"), QStringLiteral("活跃 %1 天") },
        { QStringLiteral("history.dayPeak"), QStringLiteral("单日最长观看") },
        { QStringLiteral("history.monthTitle"), QStringLiteral("%1的观看足迹") },
        { QStringLiteral("history.monthLabel"), QStringLiteral("本月观看时长") },
        { QStringLiteral("history.monthChange"), QStringLiteral("较上月同期 %1") },
        { QStringLiteral("history.monthPartial"), QStringLiteral("仅统计 %1 起保留的数据") },
        { QStringLiteral("history.monthDates"), QStringLiteral("%1 至 %2") },
        { QStringLiteral("history.streak"), QStringLiteral("连续观看") },
        { QStringLiteral("history.dayCount"), QStringLiteral("%1 天") },
        { QStringLiteral("history.oneDay"), QStringLiteral("1 天") },
        { QStringLiteral("history.recentDays"), QStringLiteral("近 %1 天") },
        { QStringLiteral("history.viewDay"), QStringLiteral("查看当日播放记录") },
        { QStringLiteral("history.rangeSummary"), QStringLiteral("时段概览") },
        { QStringLiteral("history.backRange"), QStringLiteral("返回概览") },
        { QStringLiteral("history.selectDay"), QStringLiteral("点击方格查看当日详情") },
        { QStringLiteral("history.noDay"), QStringLiteral("当天暂无观看时长") },
        { QStringLiteral("history.expiredDay"), QStringLiteral("当天数据已超出保留期") },
        { QStringLiteral("history.notRetained"), QStringLiteral("超出保留期") },
        { QStringLiteral("history.calendarLegend"), QStringLiteral("未观看,不足 30 分钟,30–59 分钟,1–2 小时,2 小时及以上") },
        { QStringLiteral("history.less"), QStringLiteral("少") },
        { QStringLiteral("history.more"), QStringLiteral("多") },
        { QStringLiteral("history.traffic"), QStringLiteral("总流量") },
        { QStringLiteral("history.delta"), QStringLiteral("变化") },
        { QStringLiteral("history.hourNote"), QStringLiteral("本地时间 · 已统计 %1") },
        { QStringLiteral("history.periodRange"), QStringLiteral("%1 至 %2") },
        { QStringLiteral("history.totalWatch"), QStringLiteral("总观看时长") },
        { QStringLiteral("history.watchWeek"), QStringLiteral("近 7 日观看时长") },
        { QStringLiteral("history.watchAverage"), QStringLiteral("活跃日均时长") },
        { QStringLiteral("history.totalTraffic"), QStringLiteral("总流量") },
        { QStringLiteral("history.dailyRecords"), QStringLiteral("每日记录") },
        { QStringLiteral("history.empty"), QStringLiteral("暂无播放历史") },
        { QStringLiteral("history.service"), QStringLiteral("服务") },
        { QStringLiteral("history.watch"), QStringLiteral("观看时长") },
        { QStringLiteral("history.traffic"), QStringLiteral("流量") },
        { QStringLiteral("history.normalTraffic"), QStringLiteral("正常流量") },
        { QStringLiteral("history.keepAliveTraffic"), QStringLiteral("保号流量") },
        { QStringLiteral("history.download"), QStringLiteral("下行") },
        { QStringLiteral("history.upload"), QStringLiteral("上行") },
        { QStringLiteral("history.totalDownload"), QStringLiteral("总下行") },
        { QStringLiteral("history.totalUpload"), QStringLiteral("总上行") },
        { QStringLiteral("history.retention"), QStringLiteral("记录保留 %1 天，过期记录会自动删除。") },
        { QStringLiteral("history.days"), QStringLiteral("天") },
    };
    return texts;
}

const QHash<QString, QString>& privacyChineseTexts()
{
    static const QHash<QString, QString> texts {
        { QStringLiteral("nav.privacy"), QStringLiteral("隐私模式") },
        { QStringLiteral("settings.privacy"), QStringLiteral("隐私") },
        { QStringLiteral("settings.privacyPin"), QStringLiteral("隐私 PIN") },
        { QStringLiteral("history.privateBadge"), QStringLiteral("隐私模式") },
        { QStringLiteral("history.subtitlePrivacy"), QStringLiteral("隐私模式下会包含过去 %1 天的隐私记录") },
        { QStringLiteral("privacy.editCards"), QStringLiteral("隐私卡片编辑") },
        { QStringLiteral("privacy.noCards"), QStringLiteral("暂无隐私服务卡片") },
        { QStringLiteral("privacy.pinTitle"), QStringLiteral("输入隐私 PIN") },
        { QStringLiteral("privacy.pinPlaceholder"), QStringLiteral("PIN") },
        { QStringLiteral("privacy.oldPin"), QStringLiteral("旧 PIN") },
        { QStringLiteral("privacy.newPin"), QStringLiteral("新 PIN") },
        { QStringLiteral("privacy.confirmPin"), QStringLiteral("确认 PIN") },
        { QStringLiteral("privacy.pinConfigured"), QStringLiteral("已设置 PIN") },
        { QStringLiteral("privacy.pinMissing"), QStringLiteral("请先在设置中设置隐私 PIN") },
        { QStringLiteral("privacy.setPin"), QStringLiteral("设置 PIN") },
        { QStringLiteral("privacy.changePin"), QStringLiteral("更改 PIN") },
        { QStringLiteral("privacy.editorTitle"), QStringLiteral("隐私卡片编辑") },
        { QStringLiteral("privacy.editorHint"), QStringLiteral("选择只在隐私模式中显示的服务卡片。") },
        { QStringLiteral("privacy.pinMismatch"), QStringLiteral("两次输入的新 PIN 不一致") },
        { QStringLiteral("privacy.pinInvalid"), QStringLiteral("PIN 需要为 4 到 12 位数字") },
        { QStringLiteral("privacy.pinWrong"), QStringLiteral("PIN 错误") },
        { QStringLiteral("privacy.pinSaved"), QStringLiteral("隐私 PIN 已更新") },
        { QStringLiteral("privacy.entered"), QStringLiteral("已进入隐私模式") },
        { QStringLiteral("privacy.exited"), QStringLiteral("已退出隐私模式") },
    };
    return texts;
}

const QHash<QString, QString>& scheduledPlaybackChineseTexts()
{
    static const QHash<QString, QString> texts {
        { QStringLiteral("nav.scheduledTasks"), QStringLiteral("保号任务") },
        { QStringLiteral("schedule.subtitle"), QStringLiteral("为 Emby 创建手动或周期运行的无声后台保号策略") },
        { QStringLiteral("schedule.add"), QStringLiteral("新建策略") },
        { QStringLiteral("schedule.edit"), QStringLiteral("编辑策略") },
        { QStringLiteral("schedule.source"), QStringLiteral("Emby 播放源") },
        { QStringLiteral("schedule.duration"), QStringLiteral("播放时长") },
        { QStringLiteral("schedule.minutes"), QStringLiteral("分钟") },
        { QStringLiteral("schedule.type"), QStringLiteral("运行策略") },
        { QStringLiteral("schedule.typeManual"), QStringLiteral("仅手动运行") },
        { QStringLiteral("schedule.typeDaily"), QStringLiteral("每天") },
        { QStringLiteral("schedule.typeWeekly"), QStringLiteral("每周") },
        { QStringLiteral("schedule.typeMonthly"), QStringLiteral("每月") },
        { QStringLiteral("schedule.typeCustomMonthly"), QStringLiteral("自定义每月日期") },
        { QStringLiteral("schedule.startTime"), QStringLiteral("开始时间") },
        { QStringLiteral("schedule.weekday"), QStringLiteral("星期") },
        { QStringLiteral("schedule.monthDay"), QStringLiteral("每月日期") },
        { QStringLiteral("schedule.customDays"), QStringLiteral("选择日期") },
        { QStringLiteral("schedule.enabled"), QStringLiteral("自动运行策略") },
        { QStringLiteral("schedule.enabledBadge"), QStringLiteral("已启用") },
        { QStringLiteral("schedule.disabledBadge"), QStringLiteral("已暂停") },
        { QStringLiteral("schedule.save"), QStringLiteral("保存策略") },
        { QStringLiteral("schedule.saveAndRun"), QStringLiteral("保存并立即开始") },
        { QStringLiteral("schedule.runNow"), QStringLiteral("立即开始") },
        { QStringLiteral("schedule.manualHint"), QStringLiteral("可以仅保存供以后手动启动，也可以保存后立即开始。") },
        { QStringLiteral("schedule.scheduledHint"), QStringLiteral("自动任务按电脑本地时间运行；正常前台播放始终优先。") },
        { QStringLiteral("schedule.empty"), QStringLiteral("暂无保号策略") },
        { QStringLiteral("schedule.noSources"), QStringLiteral("请先添加并登录 Emby 播放源") },
        { QStringLiteral("schedule.statusIdle"), QStringLiteral("可以立即开始") },
        { QStringLiteral("schedule.statusWaiting"), QStringLiteral("等待前台播放结束") },
        { QStringLiteral("schedule.statusStarting"), QStringLiteral("正在准备后台播放") },
        { QStringLiteral("schedule.statusPlaying"), QStringLiteral("正在后台播放") },
        { QStringLiteral("schedule.statusCompleted"), QStringLiteral("本次播放时长已完成") },
        { QStringLiteral("schedule.statusError"), QStringLiteral("任务执行失败") },
        { QStringLiteral("schedule.progress"), QStringLiteral("播放进度") },
        { QStringLiteral("schedule.manual"), QStringLiteral("手动启动") },
        { QStringLiteral("schedule.savedConfigs"), QStringLiteral("个已保存配置") },
        { QStringLiteral("schedule.deleteTitle"), QStringLiteral("删除播放配置") },
        { QStringLiteral("schedule.deletePrompt"), QStringLiteral("确定删除这个后台播放配置吗？") },
        { QStringLiteral("schedule.errorSource"), QStringLiteral("请选择已保存登录会话的 Emby 播放源") },
        { QStringLiteral("schedule.errorBusy"), QStringLiteral("已有后台播放任务正在运行") },
        { QStringLiteral("schedule.errorCustomDays"), QStringLiteral("请至少选择一个每月运行日期") },
        { QStringLiteral("schedule.missedTitle"), QStringLiteral("发现未执行的保号任务") },
        { QStringLiteral("schedule.missedIgnore"), QStringLiteral("本次忽略") },
        { QStringLiteral("schedule.missedRun"), QStringLiteral("立即补跑") },
        { QStringLiteral("schedule.weekday1"), QStringLiteral("星期一") },
        { QStringLiteral("schedule.weekday2"), QStringLiteral("星期二") },
        { QStringLiteral("schedule.weekday3"), QStringLiteral("星期三") },
        { QStringLiteral("schedule.weekday4"), QStringLiteral("星期四") },
        { QStringLiteral("schedule.weekday5"), QStringLiteral("星期五") },
        { QStringLiteral("schedule.weekday6"), QStringLiteral("星期六") },
        { QStringLiteral("schedule.weekday7"), QStringLiteral("星期日") },
    };
    return texts;
}
}

AppViewModel::AppViewModel(QObject* parent, QString databasePath)
    : QObject(parent)
    , m_fileDialogs(this)
    , m_databasePathOverride(databasePath)
    , m_repository(QStringLiteral("vibeplayer_session"), databasePath)
    , m_embyClient(m_embyNetworkClient, this)
    , m_jellyfinClient(m_jellyfinNetworkClient, this)
    , m_webDavDownloadPlanner(m_webDavClient)
    , m_webDavMediaProbe(m_webDavPlaybackProxy, this)
    , m_encryptedHlsPlaybackProxy(m_tsslStore, this)
    , m_m3u8sPackager(m_tsslStore, this)
    , m_encryptedHlsRestore(m_tsslStore, m_fileDialogs, m_repository,
                           [this](const QString& key) { return trText(key); }, this)
    , m_updateService(this)
    , m_scheduledPlaybackManager(m_embyClient, m_repository, this)
    , m_serviceCardLoader(this, std::move(databasePath))
    , m_webDav(m_webDavClient, m_webDavItems, this)
{
    if (!m_databasePathOverride.isEmpty()) {
        m_webDav.setLocalStorePath(m_databasePathOverride + QStringLiteral(".webdav-ui.json"));
    }
    connect(&m_webDavClient, &WebDavClient::quotaDiscovered, this,
            [this](const QString& serviceId, const WebDavQuota& quota) {
        if (m_currentWebDavCard && m_currentWebDavCard->server.id == serviceId && quota.isValid()) {
            m_webDav.onQuotaLoaded(quota);
        }
    });
    m_webDav.setCallbacks(WebDavViewModel::Callbacks {
        .loadDirectory = [this](const QUrl& directoryUrl, bool isRefresh) {
            loadWebDavDirectory(directoryUrl, isRefresh);
        },
        .openFile = [this](const WebDavItem& item, qint64 resumeSeconds) {
            openWebDavVideoItem(item, resumeSeconds);
        },
        .downloadItem = [this](const WebDavItem& item) {
            downloadWebDavItemObject(item);
        },
        .exportTssl = [this](const WebDavItem& item) {
            exportWebDavTsslItem(item);
        },
        .requestPreview = [this](const WebDavItem& item) {
            requestWebDavPreviewItem(item);
        },
        .requestMediaProbe = [this](const WebDavItem& item, const QString& revision) {
            if (!m_currentWebDavCard) return;
            const auto server = m_currentWebDavCard->server;
            m_webDavMediaProbe.probe(server, m_webDavPassword, item.url,
                                     WebDavItemListModel::canonicalUrlKey(item.url), revision,
                                     [this, serverId = server.id](const QString& canonicalUrl,
                                                                  const QString& resolvedRevision,
                                                                  const WebDavMediaProbeResult& result) {
                if (!m_currentWebDavCard || m_currentWebDavCard->server.id != serverId ||
                    m_currentView != QStringLiteral("webdav")) return;
                m_webDav.onMediaProbeResolved(QUrl(canonicalUrl, QUrl::StrictMode), resolvedRevision, result);
            });
        },
        .startAudioQueue = [this](std::vector<WebDavItem> tracks, int startIndex) {
            startWebDavAudioQueue(std::move(tracks), startIndex);
        },
        .playContinueWatching = [this](const QUrl& remoteUrl, const QString& title, qint64 resumeSeconds, bool encryptedHls) {
            WebDavItem item;
            item.url = remoteUrl;
            item.name = title.isEmpty()
                ? QUrl::fromPercentEncoding(remoteUrl.path(QUrl::FullyEncoded).section(QLatin1Char('/'), -1).toUtf8())
                : title;
            item.playable = true;
            item.encryptedHls = encryptedHls;
            openWebDavVideoItem(item, resumeSeconds);
        },
        .cancelPlaybackPrepare = [this]() {
            ++m_encryptedHlsPrepareGeneration;
            if (m_encryptedHlsPreparing) {
                m_encryptedHlsPreparing = false;
                setLoading(false);
            }
            m_webDav.setPlaybackPreparing(false);
        },
        .returnToServices = [this]() {
            backToServices();
        },
    });
    connect(&m_navidrome, &NavidromeViewModel::playRequested, this, &AppViewModel::startWebDavAudioPlayback);
    connect(&m_navidrome, &NavidromeViewModel::failed, this, [this](const QString& reason) {
        setError(trText("music." + reason));
    });
    connect(&m_navidrome, &NavidromeViewModel::traffic, this, [this](qint64 bytes) {
        recordNetworkUsage(m_navidrome.server(), bytes, 0);
    });
    const auto& bundledFamily = bundledInterfaceFontFamily();
    m_interfaceFontFamilies = QFontDatabase::families();
    m_interfaceFontFamilies.removeIf([&bundledFamily](const QString& family) {
        return QFontDatabase::isPrivateFamily(family) || family.compare(bundledFamily, Qt::CaseInsensitive) == 0;
    });
    m_interfaceFontFamilies.sort(Qt::CaseInsensitive);
    if (!bundledFamily.isEmpty()) {
        m_interfaceFontFamilies.prepend(bundledFamily);
    }
    const auto savedFontFamily = m_repository.interfaceFontFamily();
    if (m_interfaceFontFamilies.contains(savedFontFamily)) {
        m_interfaceFontFamily = savedFontFamily;
    }
    connect(this, &AppViewModel::loadingChanged, this, &AppViewModel::notifyLoadingServiceCardIdChanged);
    connect(this, &AppViewModel::currentViewChanged, this, &AppViewModel::notifyLoadingServiceCardIdChanged);
    connect(&m_serviceCardLoader, &ServiceCardLoader::ready, this, &AppViewModel::applyServiceCards);
    connect(&m_serviceCardLoader, &ServiceCardLoader::failed, this, [this](const QString& message) {
        AppLogger::warning(QStringLiteral("services"), QStringLiteral("Load service cards failed: %1").arg(message));
        setError(message);
    });
    connect(this, &AppViewModel::currentViewChanged, &m_fileDialogs, &FileDialogController::cancel);
    connect(this, &AppViewModel::currentServerChanged, &m_fileDialogs, &FileDialogController::cancel);
    connect(&m_iptvProbe, &IptvProbe::finished, this,
        [this](const QString& channelId, const QUrl& url, const IptvProbeResult& result) {
            m_iptvProbeInFlight = false;
            m_iptvProbeActiveUrl.clear();
            const auto channel = std::ranges::find(m_allIptvChannels, channelId, &IptvChannel::id);
            if (channel != m_allIptvChannels.end()) {
                IptvStreamWorkflow::applyProbe(*channel, url.toString(), result);
                const auto selected = IptvStreamSelector::select(*channel, m_iptvStreamPreference);
                if (selected.info.available && channelId != m_currentIptvChannelId) {
                    channel->width = selected.info.width;
                    channel->height = selected.info.height;
                    channel->bitrate = selected.info.bitrate;
                    channel->codec = selected.info.codec;
                    channel->probeState = selected.info.state;
                    m_iptvChannels.updateChannelProbe(channel->id, channel->width, channel->height,
                        channel->bitrate, channel->codec, channel->probeState);
                }
                persistIptvMetadata(*channel);
                emit iptvPlaybackStreamsChanged();
            }
            QTimer::singleShot(150, this, &AppViewModel::startNextIptvProbe);
        });
    connect(this, &AppViewModel::playbackChanged, this, &AppViewModel::iptvPlaybackStreamsChanged);
    connect(this, &AppViewModel::currentViewChanged, this, &AppViewModel::syncSystemPerformanceMonitor);
    connect(this, &AppViewModel::playbackChanged, this, &AppViewModel::syncSystemPerformanceMonitor);
    connect(&m_systemPerformanceMonitor,
            &SystemPerformanceMonitor::metricsChanged,
            this,
            &AppViewModel::systemPerformanceMetricsChanged);
    connect(this, &AppViewModel::languageModeChanged, this, &AppViewModel::iptvPlaybackStreamsChanged);
    connect(this, &AppViewModel::iptvStreamPreferenceChanged, this, &AppViewModel::iptvPlaybackStreamsChanged);
    m_iptvStartupTimer.setSingleShot(true);
    m_iptvStartupTimer.setParent(this);
    m_iptvStartupTimer.setInterval(20'000);
    m_iptvStartupTimer.setObjectName(QStringLiteral("iptvStartupTimeout"));
    connect(&m_iptvStartupTimer, &QTimer::timeout, this, [this] {
        if (iptvPlaybackActive() && !m_playbackStartedReported) {
            m_iptvLastPlaybackError = QStringLiteral("IPTV stream did not start within 20 seconds");
            reportPlaybackEnded(0.0, false, true);
        }
    });
    m_iptvMetadataTimer.setSingleShot(true);
    m_iptvMetadataTimer.setInterval(2000);
    connect(&m_iptvMetadataTimer, &QTimer::timeout, this, [this] {
        if (m_iptvMetadataWriteInFlight || m_pendingIptvMetadata.isEmpty()) return;
        m_iptvMetadataWriteInFlight = true;
        const auto pending = std::exchange(m_pendingIptvMetadata, {});
        const auto path = m_databasePathOverride;
        auto* watcher = new QFutureWatcher<QString>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
            m_iptvMetadataWriteInFlight = false;
            const auto error = watcher->result();
            if (!error.isEmpty())
                AppLogger::warning(QStringLiteral("iptv"), QStringLiteral("Save stream metadata failed: %1").arg(error));
            watcher->deleteLater();
            if (!m_pendingIptvMetadata.isEmpty()) m_iptvMetadataTimer.start();
        });
        watcher->setFuture(QtConcurrent::run([pending, path] {
            SessionRepository repository(serviceActivationConnectionName(), path);
            for (const auto& channel : pending) {
                const auto saved = repository.updateIptvChannelProbe(channel.playlistId, channel.id,
                    channel.width, channel.height, channel.bitrate, channel.codec,
                    channel.probeState, channel.streamInfo);
                if (!saved) return saved.error();
            }
            return QString {};
        }));
    });
    m_homeCacheWarmTimer.setSingleShot(true);
    connect(&m_homeCacheWarmTimer, &QTimer::timeout, this, &AppViewModel::backgroundRefreshHome);
    wireUsageSignals();
    m_usageFlushTimer.setInterval(usageFlushIntervalMs);
    m_usageFlushTimer.setSingleShot(false);
    connect(&m_usageFlushTimer, &QTimer::timeout, this, [this]() {
        flushPendingUsageStats(m_currentView == QStringLiteral("history"));
        if (m_lastHistoryPruneDate.isValid()) {
            pruneHistoryIfDue();
        }
    });
    m_usageFlushTimer.start();
    if (auto* app = QCoreApplication::instance()) {
        connect(app, &QCoreApplication::aboutToQuit, this, [this]() {
            m_serviceCredentials.clear();
            m_iptvProbe.cancel();
            m_iptvProbeQueue.clear();
            m_iptvProbeInFlight = false;
            m_scheduledPlaybackManager.stop();
            m_encryptedHlsRestore.cancel();
            finishPlaybackUsageTracking();
            flushPendingUsageStats(false);
        });
    }
    connect(&m_transferManager, &TransferManager::tasksChanged, this, &AppViewModel::transferTasksChanged);
    connect(&m_transferManager, &TransferManager::selectionChanged, this, &AppViewModel::transferSelectionChanged);
    // Picking another date changes which catalogue entries are visible, so the page
    // shown has to be re-parsed for that date rather than filtered in place.
    connect(&m_tsslPackages, &TsslPackageListModel::dateFilterChanged, this,
            [this]() { loadTsslPackagePage(true); });
    connect(&m_updateService, &UpdateService::checkFinished, this, [this](const UpdateCheckResult& result, const QByteArray& etag) {
        m_updateChecking = false;
        if (!etag.isEmpty()) m_repository.setUpdateEtag(etag);
        m_repository.setUpdateLastCheckedAt(QDateTime::currentDateTimeUtc());
        if (!result.success) {
            m_updateStatus = QStringLiteral("Update check failed: ") + result.error;
        } else if (result.notModified) {
            m_updateStatus = QStringLiteral("No new update");
        } else if (result.release) {
            m_latestUpdateVersion = result.release->version.toString();
            m_latestUpdateNotes = result.release->notes;
            m_latestUpdatePublishedAt = result.release->publishedAt;
            m_updateAssets = result.release->assets;
            m_updateAvailable = !m_latestUpdateVersion.isEmpty();
            m_updateStatus = m_updateAvailable ? QStringLiteral("Update available") : QStringLiteral("No new update");
            if (m_updateAvailable) m_repository.setUpdateLastVersion(m_latestUpdateVersion);
        } else {
            m_latestUpdateVersion.clear();
            m_updateAssets.clear();
            m_updateAvailable = false;
            m_updateStatus = QStringLiteral("No new update");
        }
        emit updateStateChanged();
    });
    connect(&m_updateService, &UpdateService::downloadStateChanged, this, [this](bool active) {
        m_updateDownloading = active;
        if (!active) m_updateDownloadProgress = 0.0;
        emit updateStateChanged();
    });
    connect(&m_updateService, &UpdateService::downloadProgress, this, [this](qint64 received, qint64 total) {
        m_updateDownloadProgress = total > 0 ? static_cast<double>(received) / static_cast<double>(total) : 0.0;
        emit updateStateChanged();
    });
    connect(&m_updateService, &UpdateService::downloadFailed, this, [this](const QString& error) {
        m_updateStatus = QStringLiteral("Update download failed: ") + error;
        emit updateStateChanged();
    });
    connect(&m_updateService, &UpdateService::downloadFinished, this, [this](const QString& path) {
        m_updateStatus = QStringLiteral("Update verified and opened");
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        emit updateStateChanged();
    });
    connect(&m_m3u8sPackager, &EncryptedHlsBatchPackager::runningChanged, this, &AppViewModel::m3u8sPackagingChanged);
    connect(&m_m3u8sPackager, &EncryptedHlsBatchPackager::progressChanged, this, &AppViewModel::m3u8sPackagingChanged);
    connect(&m_m3u8sPackager, &EncryptedHlsBatchPackager::phaseChanged, this, &AppViewModel::m3u8sPackagingChanged);
    connect(&m_m3u8sPackager, &EncryptedHlsBatchPackager::currentChanged, this, [this]() {
        if (!m_m3u8sPackager.isRunning()) {
            return;
        }
        if (m_m3u8sPackager.totalCount() <= 1) {
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.processingStatus"));
        } else if (m_m3u8sPackager.activeCount() > 1) {
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchParallelProcessingStatus"))
                                 .arg(m_m3u8sPackager.processedCount())
                                 .arg(m_m3u8sPackager.totalCount())
                                 .arg(m_m3u8sPackager.activeCount());
        } else {
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchProcessingStatus"))
                                 .arg(m_m3u8sPackager.currentIndex())
                                 .arg(m_m3u8sPackager.totalCount())
                                 .arg(QFileInfo(m_m3u8sPackager.currentSourcePath()).fileName());
        }
        emit m3u8sStatusChanged();
    });
    connect(&m_m3u8sPackager,
            &EncryptedHlsBatchPackager::itemCompleted,
            this,
            [this](const EncryptedHlsPackageResult& result) {
                if (m_m3u8sOutputMode == QStringLiteral("webdav")) {
                    enqueueM3u8sPackageUpload(result);
                }
                emit m3u8sStatusChanged();
            });
    connect(&m_m3u8sPackager,
            &EncryptedHlsBatchPackager::completed,
            this,
            [this](const EncryptedHlsBatchResult& result) {
        // Refresh the model once after the complete batch. Resetting it for every
        // item can repeatedly block the UI while large TSSL stores are scanned.
        refreshTsslPackages();
        const auto succeeded = result.packages.size();
        const auto failed = result.failures.size();
        if (result.requestedCount == 1 && failed == 0) {
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.completedStatus")).arg(result.segmentCount);
        } else if (result.requestedCount == 1) {
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.failedStatus"));
        } else if (failed == 0) {
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchCompletedStatus"))
                                   .arg(succeeded)
                                   .arg(result.segmentCount);
        } else if (succeeded == 0) {
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchFailedStatus")).arg(failed);
        } else {
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchPartialStatus"))
                                   .arg(succeeded)
                                   .arg(failed)
                                   .arg(result.segmentCount);
        }
        emit m3u8sStatusChanged();

        if (m_m3u8sOutputMode == QStringLiteral("webdav")) {
            m_m3u8sBatchCompleted = true;
            finishM3u8sExportIfReady();
        }

        if (!result.failures.isEmpty()) {
            constexpr qsizetype maximumVisibleFailures = 3;
            QStringList details;
            const auto visibleCount = std::min(maximumVisibleFailures, result.failures.size());
            details.reserve(static_cast<int>(visibleCount + 1));
            for (qsizetype index = 0; index < visibleCount; ++index) {
                const auto& failure = result.failures.at(index);
                details.append(trText(QStringLiteral("m3u8s.batchFileFailure"))
                                   .arg(QFileInfo(failure.sourcePath).fileName())
                                   .arg(failure.error.left(600).trimmed()));
            }
            if (result.failures.size() > visibleCount) {
                details.append(trText(QStringLiteral("m3u8s.batchMoreFailures"))
                                   .arg(result.failures.size() - visibleCount));
            }
            setError(details.join(QLatin1Char('\n')));
        }
    });
    connect(&m_m3u8sPackager,
            &EncryptedHlsBatchPackager::canceled,
            this,
            [this](const EncryptedHlsBatchResult& result) {
        refreshTsslPackages();
        const auto processed = result.packages.size() + result.failures.size();
        m_m3u8sStatus = result.requestedCount == 1
            ? trText(QStringLiteral("m3u8s.canceledStatus"))
            : trText(QStringLiteral("m3u8s.batchCanceledStatus"))
                  .arg(processed)
                  .arg(result.requestedCount);
        if (m_m3u8sOutputMode == QStringLiteral("webdav")) {
            m_m3u8sBatchCompleted = true;
            finishM3u8sExportIfReady();
        }
        emit m3u8sStatusChanged();
    });
    connect(&m_transferManager, &TransferManager::taskProgress, this,
            [this](const QString& taskId, qint64 done, qint64 total) {
        if (!m_m3u8sUploadTaskPaths.contains(taskId)) {
            return;
        }
        const auto previous = m_m3u8sUploadTaskDone.value(taskId, 0);
        const auto normalizedDone = std::max<qint64>(0, done);
        if (normalizedDone >= previous) {
            m_m3u8sUploadDoneBytes += normalizedDone - previous;
        } else {
            m_m3u8sUploadDoneBytes = std::max<qint64>(0,
                                                       m_m3u8sUploadDoneBytes - (previous - normalizedDone));
        }
        m_m3u8sUploadTaskDone.insert(taskId, normalizedDone);
        if (total > 0) {
            m_m3u8sUploadTaskTotals.insert(taskId, total);
        }
        emit m3u8sPackagingChanged();
    });
    connect(&m_transferManager, &TransferManager::taskFinished, this,
            [this](const QString& taskId, bool ok, const QString& message) {
        if (m_m3u8sUploadTaskPaths.contains(taskId)) {
            const auto path = m_m3u8sUploadTaskPaths.take(taskId);
            const auto total = m_m3u8sUploadTaskTotals.take(taskId);
            const auto done = m_m3u8sUploadTaskDone.take(taskId);
            if (ok && total > done) {
                m_m3u8sUploadDoneBytes += total - done;
            }
            if (!ok) {
                ++m_m3u8sUploadFailures;
                if (!path.isEmpty() && !copyM3u8sPath(path, m_m3u8sFallbackDirectory)) {
                    AppLogger::warning(QStringLiteral("encrypted-hls"),
                                       QStringLiteral("Unable to preserve failed upload locally: %1").arg(path));
                }
                m_m3u8sStatus = trText(QStringLiteral("m3u8s.uploadFailedStatus")).arg(message);
                emit m3u8sStatusChanged();
            } else if (!path.isEmpty() && m_m3u8sKeepSuccessfulLocal) {
                copyM3u8sPath(path, m_m3u8sFallbackDirectory);
            }
            m_m3u8sPendingUploads = std::max(0, m_m3u8sPendingUploads - 1);
            if (m_m3u8sPendingUploads == 0 && m_m3u8sBatchCompleted) {
                finishM3u8sExportIfReady();
            }
            emit m3u8sPackagingChanged();
        }
    });
    m_webDavRefreshTimer.setParent(this);
    m_webDavRefreshTimer.setObjectName(QStringLiteral("webDavRefreshTimer"));
    m_webDavRefreshTimer.setSingleShot(true);
    m_webDavRefreshTimer.setInterval(200);
    connect(&m_webDavRefreshTimer, &QTimer::timeout, this, [this]() {
        if (m_currentWebDavCard && m_currentView == QStringLiteral("webdav") &&
            m_currentWebDavCard->server.id == m_webDavRefreshServiceId &&
            ensureDirectoryUrl(m_webDavCurrentUrl) == m_webDavRefreshDirectory) {
            refreshWebDavDirectory();
        }
    });
    connect(&m_transferManager, &TransferManager::remoteWriteCompleted, this,
            [this](const QString& serviceId, QUrl remoteUrl) {
        if (!m_currentWebDavCard || m_currentView != QStringLiteral("webdav") ||
            m_currentWebDavCard->server.id != serviceId) return;
        // A MKCOL URL can end with '/'; remove it before finding its parent.
        auto path = remoteUrl.path();
        if (path.endsWith(QLatin1Char('/'))) path.chop(1);
        remoteUrl.setPath(path);
        const auto parent = ensureDirectoryUrl(remoteUrl.adjusted(QUrl::RemoveFilename | QUrl::RemoveQuery | QUrl::RemoveFragment));
        if (parent != ensureDirectoryUrl(m_webDavCurrentUrl)) return;
        m_webDavRefreshServiceId = serviceId;
        m_webDavRefreshDirectory = parent;
        m_webDavRefreshTimer.start();
    });
    connect(&m_scheduledPlaybackManager,
            &ScheduledPlaybackManager::statusChanged,
            this,
            [this]() {
                emit scheduledPlaybackStatusChanged();

                const auto status = m_scheduledPlaybackManager.status();
                if (status == QStringLiteral("completed") ||
                    status == QStringLiteral("error") ||
                    status == QStringLiteral("idle")) {
                    flushPendingUsageStats(m_currentView == QStringLiteral("history"));
                }
            });
    connect(&m_scheduledPlaybackManager,
            &ScheduledPlaybackManager::scheduleStateChanged,
            this,
            &AppViewModel::refreshScheduledPlaybackTasks);
    connect(&m_scheduledPlaybackManager,
            &ScheduledPlaybackManager::missedTasksChanged,
            this,
            &AppViewModel::missedScheduledPlaybackTasksChanged);
    connect(&m_tsslBackupService, &TsslBackupService::stageChanged, this,
            &AppViewModel::updateTsslBackupProgress);
    connect(&m_tsslBackupService, &TsslBackupService::restoreProgressChanged, this,
            [this](int completed, int total) {
                if (completed == 0) {
                    AppLogger::info(QStringLiteral("tssl-backup"),
                                    QStringLiteral("Found %1 remote TSSL backups; starting downloads").arg(total));
                }
            });
}

AppViewModel::~AppViewModel()
{
    if (m_tsslBackupCancellation) m_tsslBackupCancellation->store(true);
}

QString normalizedM3u8sContainerFormat(const QString& value)
{
    return value.compare(QStringLiteral("m3u8s"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("m3u8s")
        : QStringLiteral("m3u8sp");
}

QString AppViewModel::serverUrl() const
{
    return m_serverUrl;
}

void AppViewModel::setServerUrl(const QString& value)
{
    if (m_serverUrl == value) {
        return;
    }
    m_serverUrl = value;
    emit serverUrlChanged();
}

QString AppViewModel::serverName() const
{
    return m_serverName;
}

void AppViewModel::setServerName(const QString& value)
{
    if (m_serverName == value) {
        return;
    }
    m_serverName = value;
    ++m_serviceEditorRevision;
    emit serverNameChanged();
}

QString AppViewModel::username() const
{
    return m_username;
}

void AppViewModel::setUsername(const QString& value)
{
    if (m_username == value) {
        return;
    }
    m_username = value;
    emit usernameChanged();
}

QString AppViewModel::password() const
{
    return m_password;
}

void AppViewModel::setPassword(const QString& value)
{
    if (m_password == value) {
        return;
    }
    m_password = value;
    emit passwordChanged();
}

QString AppViewModel::serviceType() const
{
    return serviceTypeToString(m_serviceType);
}

void AppViewModel::setServiceType(const QString& value)
{
    const auto type = serviceTypeFromString(value);
    if (m_serviceType == type) {
        return;
    }
    m_serviceType = type;
    ++m_serviceEditorRevision;
    emit serviceTypeChanged();
}

bool AppViewModel::trustSelfSignedCertificate() const
{
    return m_trustSelfSignedCertificate;
}

void AppViewModel::setTrustSelfSignedCertificate(bool value)
{
    if (m_trustSelfSignedCertificate == value) {
        return;
    }
    m_trustSelfSignedCertificate = value;
    emit trustSelfSignedCertificateChanged();
}

bool AppViewModel::autoLogin() const
{
    return m_autoLogin;
}

void AppViewModel::setAutoLogin(bool value)
{
    if (m_autoLogin == value) {
        return;
    }
    m_autoLogin = value;
    emit autoLoginChanged();
}

QString AppViewModel::iptvFilePath() const
{
    return m_iptvFilePath;
}

void AppViewModel::setIptvFilePath(const QString& value)
{
    const auto normalized = QUrl(value).isLocalFile() ? QUrl(value).toLocalFile() : value;
    if (m_iptvFilePath == normalized) {
        return;
    }
    m_iptvFilePath = normalized;
    ++m_serviceEditorRevision;
    emit iptvFilePathChanged();
}

QString AppViewModel::iptvSearchText() const
{
    return m_iptvSearchText;
}

void AppViewModel::setIptvSearchText(const QString& value)
{
    if (m_iptvSearchText == value) {
        return;
    }
    m_iptvSearchText = value;
    emit iptvSearchTextChanged();
    applyIptvFilters();
}

QString AppViewModel::iptvSelectedGroup() const
{
    return m_iptvSelectedGroup;
}

QStringList AppViewModel::iptvGroups() const
{
    return m_iptvGroups;
}

QString AppViewModel::iptvStreamPreference() const
{
    return m_iptvStreamPreference;
}

void AppViewModel::setIptvStreamPreference(const QString& value)
{
    const auto normalized = value.trimmed().compare(QStringLiteral("dataSaver"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("dataSaver") : QStringLiteral("quality");
    if (m_iptvStreamPreference == normalized) return;
    m_iptvStreamPreference = normalized;
    m_repository.setIptvStreamPreference(normalized);
    emit iptvStreamPreferenceChanged();
    if (m_currentIptvCard) {
        applyIptvFilters();
    }
}

IptvChannelListModel* AppViewModel::iptvChannels()
{
    return &m_iptvChannels;
}

bool AppViewModel::iptvPlaybackActive() const
{
    return m_currentIptvCard.has_value() && !m_currentIptvChannelId.isEmpty();
}

QString AppViewModel::currentIptvChannelId() const
{
    return m_currentIptvChannelId;
}

QVariantList AppViewModel::iptvPlaybackStreams() const
{
    QVariantList rows;
    const auto channel = std::ranges::find(m_allIptvChannels, m_currentIptvChannelId, &IptvChannel::id);
    if (!iptvPlaybackActive() || channel == m_allIptvChannels.end()) return rows;
    const auto sources = channel->streamUrls.isEmpty() ? QStringList {channel->streamUrl} : channel->streamUrls;
    auto candidates = IptvStreamSelector::candidates(*channel, m_iptvStreamPreference);
    // Keep source rows in import order while background measurements arrive.
    QHash<QString, qsizetype> sourceOrder;
    for (qsizetype index = 0; index < sources.size(); ++index) sourceOrder.insert(sources[index], index);
    std::stable_sort(candidates.begin(), candidates.end(), [&sourceOrder](const auto& a, const auto& b) {
        return sourceOrder.value(a.sourceUrl) < sourceOrder.value(b.sourceUrl);
    });
    for (const auto& candidate : candidates) {
        const auto id = IptvStreamSelector::selectionId(candidate);
        QStringList details;
        if (candidate.info.width > 0 && candidate.info.height > 0)
            details << QStringLiteral("%1×%2").arg(candidate.info.width).arg(candidate.info.height);
        else {
            auto state = candidate.info.state;
            if (candidate.sourceUrl == m_iptvProbeActiveUrl && m_iptvProbeInFlight) state = QStringLiteral("running");
            else if (std::ranges::any_of(m_iptvProbeQueue, [&](const auto& task) { return task.url.toString() == candidate.sourceUrl; }))
                state = QStringLiteral("waiting");
            else if (QUrl(candidate.sourceUrl).scheme() != QStringLiteral("http") &&
                     QUrl(candidate.sourceUrl).scheme() != QStringLiteral("https")) state = QStringLiteral("unsupported");
            else if (state == QStringLiteral("playback-failed")) state = QStringLiteral("unavailable");
            else if (state.isEmpty()) state = QStringLiteral("waiting");
            else if (state == QStringLiteral("available") || state == QStringLiteral("measured") || state == QStringLiteral("playback"))
                state = QStringLiteral("sample-incomplete");
            details << trText(QStringLiteral("iptv.probe.") + state);
        }
        if (candidate.info.bitrate > 0)
            details << QStringLiteral("%1 Mbps").arg(candidate.info.bitrate / 1'000'000.0, 0, 'f', 1);
        if (!candidate.info.codec.isEmpty()) details << candidate.info.codec.toUpper();
        const auto failed = !candidate.info.available && candidate.info.checkedAt.isValid();
        if (failed) details << trText(QStringLiteral("iptv.routeUnavailable"));
        rows.append(QVariantMap {{QStringLiteral("id"), id},
            {QStringLiteral("label"), trText(QStringLiteral("iptv.routeLabel")).arg(sources.indexOf(candidate.sourceUrl) + 1)},
            {QStringLiteral("detail"), details.join(QStringLiteral(" · "))},
            {QStringLiteral("current"), id == m_currentIptvSelectionId}, {QStringLiteral("failed"), failed}});
    }
    return rows;
}

void AppViewModel::setIptvStreamMenuVisible(bool visible)
{
    visible = visible && iptvPlaybackActive() && m_currentView == QStringLiteral("player");
    if (m_iptvStreamMenuVisible == visible) return;
    m_iptvStreamMenuVisible = visible;
    if (visible) scheduleIptvProbes(true);
    else if (m_iptvProbeDetailed) {
        m_iptvProbe.cancel();
        m_iptvProbeQueue.clear();
        m_iptvProbeInFlight = false;
        m_iptvProbeActiveUrl.clear();
    }
    emit iptvPlaybackStreamsChanged();
}

void AppViewModel::switchIptvPlaybackStream(const QString& selectionId)
{
    if (!iptvPlaybackActive() || m_currentView != QStringLiteral("player")) return;
    if (selectionId == m_currentIptvSelectionId && !hasError() && !m_iptvFailurePending) return;
    const auto channel = std::ranges::find(m_allIptvChannels, m_currentIptvChannelId, &IptvChannel::id);
    if (channel == m_allIptvChannels.end()) return;
    const auto candidates = IptvStreamSelector::candidates(*channel, m_iptvStreamPreference);
    const auto selected = std::ranges::find_if(candidates, [&](const auto& candidate) {
        return IptvStreamSelector::selectionId(candidate) == selectionId;
    });
    if (selected == candidates.end()) return;
    clearError();
    startIptvChannelPlayback(*channel, selectionId);
    AppLogger::info(QStringLiteral("iptv"), QStringLiteral("User selected a playback stream"));
}

LocalMediaRootListModel* AppViewModel::localMediaRoots()
{
    return &m_localMediaRoots;
}

LocalMediaItemListModel* AppViewModel::localMediaItems()
{
    return &m_localMediaItems;
}

QString AppViewModel::localMediaCurrentPath() const
{
    return m_localMediaCurrentPath;
}

QString AppViewModel::localMediaRootName() const
{
    return m_currentLocalMediaRoot ? m_currentLocalMediaRoot->name : QString {};
}

bool AppViewModel::localMediaDirectoryOpen() const
{
    return m_currentLocalMediaRoot.has_value() && !m_localMediaCurrentPath.isEmpty();
}

bool AppViewModel::localMediaLoading() const
{
    return m_localMediaLoading;
}

QString AppViewModel::linkPlaybackAddress() const
{
    return m_linkPlaybackAddress;
}

void AppViewModel::setLinkPlaybackAddress(const QString& value)
{
    if (m_linkPlaybackAddress == value) {
        return;
    }
    m_linkPlaybackAddress = value;
    emit linkPlaybackAddressChanged();
}

LinkPlaybackHistoryListModel* AppViewModel::linkPlaybackHistory()
{
    return &m_linkPlaybackHistory;
}

WebDavItemListModel* AppViewModel::webDavItems()
{
    return &m_webDavItems;
}

WebDavViewModel* AppViewModel::webDav()
{
    return &m_webDav;
}

WebDavAudioQueueModel* AppViewModel::webDavAudioQueue()
{
    return m_webDav.audioQueue();
}

QString AppViewModel::webDavAudioCurrentUrl() const
{
    if (m_navidrome.active()) return {};
    if (m_webDavAudioCurrentIndex < 0 ||
        m_webDavAudioCurrentIndex >= static_cast<int>(m_webDavAudioQueue.size())) {
        return {};
    }
    return WebDavItemListModel::canonicalUrlKey(m_webDavAudioQueue[static_cast<size_t>(m_webDavAudioCurrentIndex)].url);
}

QString AppViewModel::webDavCurrentPath() const
{
    return m_webDavCurrentUrl.path(QUrl::FullyDecoded);
}

bool AppViewModel::webDavUploadPreparing() const
{
    return m_webDavUploadPreparing;
}

bool AppViewModel::webDavCreatingFolder() const
{
    return m_webDavCreatingFolder;
}

QString AppViewModel::webDavDisplayMode() const
{
    return m_webDavDisplayMode;
}

QString AppViewModel::webDavTsslStatus() const
{
    return m_webDavTsslStatus;
}

QString AppViewModel::tsslBackupTarget() const
{
    return m_tsslBackupTarget;
}

void AppViewModel::setTsslBackupTarget(const QString& value)
{
    const auto normalized = value.trimmed().toLower();
    const auto target = normalized == QStringLiteral("local")
        || normalized == QStringLiteral("webdav") || normalized == QStringLiteral("s3")
        ? normalized : QStringLiteral("none");
    if (m_tsslBackupTarget == target) return;
    m_tsslBackupTarget = target;
    m_repository.setTsslBackupTarget(target);
    emit tsslBackupChanged();
}

QString AppViewModel::tsslBackupFormat() const
{
    return m_tsslBackupFormat;
}

void AppViewModel::setTsslBackupFormat(const QString& value)
{
    const auto format = value.trimmed().toLower() == QStringLiteral("files")
        ? QStringLiteral("files") : QStringLiteral("zip");
    if (m_tsslBackupFormat == format) return;
    if (const auto saved = WorkflowSettings::set(QStringLiteral("tsslBackup/format"), format); !saved) {
        setError(saved.error());
        return;
    }
    m_tsslBackupFormat = format;
    emit tsslBackupChanged();
}

QString AppViewModel::tsslBackupLocalPath() const
{
    return m_tsslBackupLocalPath;
}

void AppViewModel::setTsslBackupLocalPath(const QString& value)
{
    const auto normalized = value.trimmed().isEmpty()
        ? QString()
        : QFileInfo(value.trimmed()).absoluteFilePath();
    if (m_tsslBackupLocalPath == normalized) return;
    m_tsslBackupLocalPath = normalized;
    m_repository.setTsslBackupLocalPath(normalized);
    emit tsslBackupChanged();
}

QString AppViewModel::tsslBackupWebDavServiceId() const { return m_tsslBackupWebDavServiceId; }

void AppViewModel::setTsslBackupWebDavServiceId(const QString& value)
{
    if (m_tsslBackupWebDavServiceId == value) return;
    m_tsslBackupWebDavServiceId = value;
    m_repository.setTsslBackupWebDavServiceId(value);
    emit tsslBackupChanged();
}

QString AppViewModel::tsslBackupWebDavPath() const { return m_tsslBackupWebDavPath; }

void AppViewModel::setTsslBackupWebDavPath(const QString& value)
{
    auto normalized = value.trimmed();
    while (normalized.startsWith(QLatin1Char('/'))) normalized.remove(0, 1);
    if (m_tsslBackupWebDavPath == normalized) return;
    m_tsslBackupWebDavPath = normalized;
    m_repository.setTsslBackupWebDavPath(normalized);
    emit tsslBackupChanged();
}

QVariantList AppViewModel::tsslBackupWebDavServices() const
{
    QVariantList services;
    for (int row = 0; row < m_services.count(); ++row) {
        const auto card = m_services.cardAt(row);
        if (!card || card->server.serviceType != ServiceType::WebDAV) continue;
        services.push_back(QVariantMap {{QStringLiteral("id"), card->server.id},
                                        {QStringLiteral("name"), card->server.name}});
    }
    return services;
}

QString AppViewModel::tsslBackupS3Endpoint() const { return m_tsslBackupS3Endpoint; }
void AppViewModel::setTsslBackupS3Endpoint(const QString& value)
{
    if (m_tsslBackupS3Endpoint == value) return;
    m_tsslBackupS3Endpoint = value.trimmed();
    m_repository.setTsslBackupS3Endpoint(m_tsslBackupS3Endpoint);
    emit tsslBackupChanged();
}

QString AppViewModel::tsslBackupS3Bucket() const { return m_tsslBackupS3Bucket; }
void AppViewModel::setTsslBackupS3Bucket(const QString& value)
{
    if (m_tsslBackupS3Bucket == value) return;
    m_tsslBackupS3Bucket = value.trimmed();
    m_repository.setTsslBackupS3Bucket(m_tsslBackupS3Bucket);
    emit tsslBackupChanged();
}

QString AppViewModel::tsslBackupS3Region() const { return m_tsslBackupS3Region; }
void AppViewModel::setTsslBackupS3Region(const QString& value)
{
    if (m_tsslBackupS3Region == value) return;
    m_tsslBackupS3Region = value.trimmed();
    m_repository.setTsslBackupS3Region(m_tsslBackupS3Region);
    emit tsslBackupChanged();
}

QString AppViewModel::tsslBackupS3Prefix() const { return m_tsslBackupS3Prefix; }
void AppViewModel::setTsslBackupS3Prefix(const QString& value)
{
    if (m_tsslBackupS3Prefix == value) return;
    m_tsslBackupS3Prefix = value.trimmed();
    m_repository.setTsslBackupS3Prefix(m_tsslBackupS3Prefix);
    emit tsslBackupChanged();
}

QString AppViewModel::tsslBackupS3AccessKey() const { return m_tsslBackupS3AccessKey; }
void AppViewModel::setTsslBackupS3AccessKey(const QString& value)
{
    if (m_tsslBackupS3AccessKey == value) return;
    m_tsslBackupS3AccessKey = value.trimmed();
    m_repository.setTsslBackupS3AccessKey(m_tsslBackupS3AccessKey);
    emit tsslBackupChanged();
}

bool AppViewModel::tsslBackupS3SecretConfigured() const { return m_tsslBackupS3SecretConfigured; }
bool AppViewModel::tsslBackupRunning() const { return m_tsslBackupRunning; }
bool AppViewModel::tsslBackupCancelable() const { return m_tsslBackupCancelable; }
QString AppViewModel::tsslBackupStatus() const { return m_tsslBackupStatus; }

TsslPackageListModel* AppViewModel::tsslPackages()
{
    return &m_tsslPackages;
}

TsslPackageListModel* AppViewModel::tsslBatchPackages()
{
    return &m_tsslBatchPackages;
}

bool AppViewModel::tsslPackagesHasMore() const
{
    return m_tsslPackagesHasMore;
}

bool AppViewModel::tsslPackagesLoading() const
{
    return m_tsslPackagesLoading;
}

bool AppViewModel::m3u8sPackaging() const
{
    return m_m3u8sPreparing || m_m3u8sPackager.isRunning() || m_m3u8sUploading;
}

double AppViewModel::m3u8sPackagingProgress() const
{
    return m_m3u8sPreparing ? 0.0 : m_m3u8sPackager.progress();
}

QString AppViewModel::m3u8sPackagingPhase() const
{
    if (m_m3u8sUploading) {
        return QStringLiteral("uploading");
    }
    if (!m_m3u8sPreparing) {
        return m_m3u8sPackager.phase();
    }
    return m_m3u8sSourceScanCanceled &&
            m_m3u8sSourceScanCanceled->load(std::memory_order_relaxed)
        ? QStringLiteral("canceling")
        : QStringLiteral("discovering");
}

QString AppViewModel::m3u8sStatus() const
{
    return m_m3u8sStatus;
}

bool AppViewModel::m3u8sBatchExporting() const
{
    return m_m3u8sBatchExporting;
}

QStringList AppViewModel::m3u8sSelectedSources() const
{
    return m_m3u8sSelectedSources;
}

bool AppViewModel::m3u8sFfmpegAvailable() const
{
    // Requires a completed probe, not just the last verdict: once the path
    // override changed, the previous answer describes a binary the next job would
    // not use, so a re-probe in flight must gate the packaging controls.
    return m_ffmpegProbed && m_ffmpegCapability.usable();
}

QString AppViewModel::ffmpegCapabilityState() const
{
    if (!m_ffmpegProbed) {
        return QStringLiteral("probing");
    }
    switch (m_ffmpegCapability.state) {
    case FfmpegCapability::State::Available:
        return QStringLiteral("available");
    case FfmpegCapability::State::Incompatible:
        return QStringLiteral("incompatible");
    case FfmpegCapability::State::Unavailable:
        return QStringLiteral("unavailable");
    }
    return QStringLiteral("unavailable");
}

QString AppViewModel::ffmpegCapabilityDetail() const
{
    return m_ffmpegCapability.detail;
}

bool AppViewModel::ffmpegWarningVisible() const
{
    return m_ffmpegWarningVisible;
}

void AppViewModel::acknowledgeFfmpegWarning()
{
    if (!m_ffmpegWarningVisible) {
        return;
    }
    m_ffmpegWarningVisible = false;
    // Remember the dismissal: re-configuring the path re-runs the probe, and a
    // modal that reappeared on every failed attempt would be unusable. The next
    // usable answer clears it, so a later real regression still warns.
    m_ffmpegWarningAcknowledged = true;
    emit ffmpegCapabilityChanged();
}

void AppViewModel::startFfmpegCapabilityProbe()
{
    // The probe spawns an ffmpeg child process (-version), so it runs on the
    // concurrent pool and reports back through the watcher.
    if (m_ffmpegProbeInFlight) {
        // Re-configuring the path while a probe still runs must not let two
        // answers interleave; remember it and re-probe once this one lands.
        m_ffmpegReprobeRequested = true;
        return;
    }
    m_ffmpegProbeInFlight = true;
    m_ffmpegProbed = false;
    // The warning keeps its previous state until the new answer arrives, so
    // fixing the path does not make the dialog blink.
    emit ffmpegCapabilityChanged();
    auto* watcher = new QFutureWatcher<FfmpegCapability>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher]() {
        m_ffmpegCapability = watcher->result();
        watcher->deleteLater();
        m_ffmpegProbeInFlight = false;
        m_ffmpegProbed = true;
        m_ffmpegWarningVisible = !m_ffmpegCapability.usable() && !m_ffmpegWarningAcknowledged;
        if (m_ffmpegCapability.usable()) {
            m_ffmpegWarningAcknowledged = false;
        }
        emit ffmpegCapabilityChanged();
        if (m_ffmpegReprobeRequested) {
            m_ffmpegReprobeRequested = false;
            startFfmpegCapabilityProbe();
        }
    });
    watcher->setFuture(QtConcurrent::run([]() {
        return FfmpegCapabilityProbe::run(EncryptedHlsPackager::locateFfmpegExecutable());
    }));
}

int AppViewModel::m3u8sSegmentDuration() const
{
    return m_m3u8sSegmentDuration;
}

void AppViewModel::setM3u8sSegmentDuration(int value)
{
    const auto normalized = std::clamp(value, 2, 30);
    if (m_m3u8sSegmentDuration == normalized) {
        return;
    }
    m_m3u8sSegmentDuration = normalized;
    static_cast<void>(WorkflowSettings::set(QStringLiteral("m3u8s/segmentDuration"), QString::number(normalized)));
    emit m3u8sSegmentDurationChanged();
}

int AppViewModel::m3u8sParallelJobs() const
{
    return m_m3u8sParallelJobs;
}

void AppViewModel::setM3u8sParallelJobs(int value)
{
    const auto normalized = std::clamp(value, 1, EncryptedHlsBatchPackager::maximumParallelJobs());
    if (m_m3u8sParallelJobs == normalized) {
        return;
    }
    m_m3u8sParallelJobs = normalized;
    m_repository.setM3u8sParallelJobs(normalized);
    emit m3u8sParallelJobsChanged();
}

int AppViewModel::m3u8sMaximumParallelJobs() const
{
    return EncryptedHlsBatchPackager::maximumParallelJobs();
}

QString AppViewModel::m3u8sOutputDirectory() const
{
    return m_m3u8sOutputDirectory;
}

QString AppViewModel::m3u8sFfmpegPath() const
{
    return m_m3u8sFfmpegPath;
}

void AppViewModel::setM3u8sFfmpegPath(const QString& executablePath)
{
    if (m3u8sPackaging()) {
        // A running job already resolved the binary it uses; changing it here
        // would leave the status chip describing something the job is not using.
        AppLogger::warning(QStringLiteral("m3u8s"),
                           QStringLiteral("FFmpeg path change rejected while packaging runs: %1")
                               .arg(executablePath));
        setError(trText(QStringLiteral("m3u8s.ffmpegPathLocked")));
        return;
    }
    const auto trimmed = executablePath.trimmed();
    const auto next = trimmed.isEmpty() ? QString() : QFileInfo(trimmed).absoluteFilePath();
    if (next == m_m3u8sFfmpegPath) {
        return;
    }
    m_m3u8sFfmpegPath = next;
    m_repository.setM3u8sFfmpegExecutable(m_m3u8sFfmpegPath);
    EncryptedHlsPackager::setConfiguredExecutablePath(m_m3u8sFfmpegPath);
    emit m3u8sSettingsChanged();
    // Re-probe immediately: the user picked this path precisely because the
    // automatic answer was wrong, so making them restart to see the effect
    // would defeat the override. A path that turns out to be unusable is kept
    // (and reported by the probe) rather than silently dropped.
    startFfmpegCapabilityProbe();
}

QString AppViewModel::ffmpegEffectivePath() const
{
    return m_ffmpegCapability.executable;
}

QString AppViewModel::m3u8sOutputMode() const
{
    return m_m3u8sOutputMode;
}

void AppViewModel::setM3u8sOutputMode(const QString& value)
{
    const auto normalized = value == QStringLiteral("webdav") ? QStringLiteral("webdav") : QStringLiteral("local");
    if (m_m3u8sOutputMode == normalized) {
        return;
    }
    m_m3u8sOutputMode = normalized;
    m_repository.setM3u8sOutputMode(normalized);
    emit m3u8sSettingsChanged();
}

QString AppViewModel::m3u8sWebDavServiceId() const
{
    return m_m3u8sWebDavServiceId;
}

void AppViewModel::setM3u8sWebDavServiceId(const QString& value)
{
    if (m_m3u8sWebDavServiceId == value) {
        return;
    }
    m_m3u8sWebDavServiceId = value;
    m_repository.setM3u8sWebDavServiceId(value);
    emit m3u8sSettingsChanged();
}

QString AppViewModel::m3u8sWebDavPath() const
{
    return m_m3u8sWebDavPath;
}

QString AppViewModel::m3u8sFallbackDirectory() const
{
    return m_m3u8sFallbackDirectory;
}

QString AppViewModel::m3u8sTemporaryDirectory() const
{
    return m_m3u8sTemporaryDirectory;
}

bool AppViewModel::m3u8sKeepSuccessfulLocal() const
{
    return m_m3u8sKeepSuccessfulLocal;
}

void AppViewModel::setM3u8sKeepSuccessfulLocal(bool value)
{
    if (m_m3u8sKeepSuccessfulLocal == value) {
        return;
    }
    m_m3u8sKeepSuccessfulLocal = value;
    m_repository.setM3u8sKeepSuccessfulLocal(value);
    emit m3u8sSettingsChanged();
}

QVariantList AppViewModel::m3u8sWebDavServices() const
{
    QVariantList services;
    for (int row = 0; row < m_services.count(); ++row) {
        const auto card = m_services.cardAt(row);
        if (!card || card->server.serviceType != ServiceType::WebDAV) {
            continue;
        }
        services.push_back(QVariantMap {
            { QStringLiteral("id"), card->server.id },
            { QStringLiteral("name"), card->server.name },
            { QStringLiteral("baseUrl"), card->server.baseUrl },
        });
    }
    return services;
}

WebDavItemListModel* AppViewModel::m3u8sWebDavDirectories()
{
    return &m_m3u8sWebDavDirectories;
}

QString AppViewModel::m3u8sWebDavPickerPath() const
{
    return m_m3u8sWebDavPickerUrl.path(QUrl::FullyDecoded);
}

bool AppViewModel::m3u8sWebDavPickerLoading() const
{
    return m_m3u8sWebDavPickerLoading;
}

bool AppViewModel::m3u8sUploading() const
{
    return m_m3u8sUploading;
}

double AppViewModel::m3u8sUploadProgress() const
{
    if (m_m3u8sUploadTotalBytes <= 0) {
        return m_m3u8sPendingUploads == 0 && m_m3u8sBatchCompleted ? 1.0 : 0.0;
    }
    return std::clamp(static_cast<double>(m_m3u8sUploadDoneBytes) /
                          static_cast<double>(m_m3u8sUploadTotalBytes), 0.0, 1.0);
}

QString AppViewModel::m3u8sVideoEncoding() const
{
    return m_m3u8sVideoEncoding;
}

void AppViewModel::setM3u8sVideoEncoding(const QString& value)
{
    const auto normalized = normalizedM3u8sVideoEncoding(value);
    if (m_m3u8sVideoEncoding == normalized) {
        return;
    }
    m_m3u8sVideoEncoding = normalized;
    m_repository.setM3u8sVideoEncoding(normalized);
    emit m3u8sSettingsChanged();
}

QStringList AppViewModel::m3u8sAutoVideoCodecs() const
{
    return m_m3u8sAutoVideoCodecs;
}

void AppViewModel::setM3u8sAutoVideoCodecs(const QStringList& codecs)
{
    const auto normalized = normalizedM3u8sAutoVideoCodecs(codecs);
    if (m_m3u8sAutoVideoCodecs == normalized) {
        return;
    }
    m_m3u8sAutoVideoCodecs = normalized;
    m_repository.setM3u8sAutoVideoCodecs(normalized);
    emit m3u8sSettingsChanged();
}

QString AppViewModel::m3u8sAutoVideoTarget() const
{
    return m_m3u8sAutoVideoTarget;
}

void AppViewModel::setM3u8sAutoVideoTarget(const QString& value)
{
    const auto normalized = normalizedM3u8sAutoVideoTarget(value);
    if (m_m3u8sAutoVideoTarget == normalized) {
        return;
    }
    m_m3u8sAutoVideoTarget = normalized;
    m_repository.setM3u8sAutoVideoTarget(normalized);
    emit m3u8sSettingsChanged();
}

QString AppViewModel::m3u8sAudioEncoding() const
{
    return m_m3u8sAudioEncoding;
}

void AppViewModel::setM3u8sAudioEncoding(const QString& value)
{
    const auto normalized = normalizedM3u8sAudioEncoding(value);
    if (m_m3u8sAudioEncoding == normalized) {
        return;
    }
    m_m3u8sAudioEncoding = normalized;
    m_repository.setM3u8sAudioEncoding(normalized);
    emit m3u8sSettingsChanged();
}

QString AppViewModel::m3u8sVideoQuality() const
{
    return m_m3u8sVideoQuality;
}

void AppViewModel::setM3u8sVideoQuality(const QString& value)
{
    const auto normalized = normalizedM3u8sVideoQuality(value);
    if (m_m3u8sVideoQuality == normalized) {
        return;
    }
    m_m3u8sVideoQuality = normalized;
    m_repository.setM3u8sVideoQuality(normalized);
    emit m3u8sSettingsChanged();
}

bool AppViewModel::webDavAudioPlaybackActive() const
{
    return m_webDavAudioPlaybackActive;
}

int AppViewModel::webDavAudioCurrentIndex() const
{
    return m_webDavAudioCurrentIndex;
}

int AppViewModel::webDavAudioQueueCount() const
{
    if (m_navidrome.active()) return static_cast<int>(m_navidrome.queue().size());
    return static_cast<int>(m_webDavAudioQueue.size());
}

QString AppViewModel::webDavAudioCurrentName() const
{
    if (m_navidrome.active()) return m_navidrome.queue().value(m_webDavAudioCurrentIndex).toMap().value("name").toString();
    if (m_webDavAudioCurrentIndex < 0 ||
        m_webDavAudioCurrentIndex >= static_cast<int>(m_webDavAudioQueue.size())) {
        return {};
    }
    return m_webDavAudioQueue[static_cast<size_t>(m_webDavAudioCurrentIndex)].name;
}

QString AppViewModel::webDavAudioRepeatMode() const
{
    return m_webDavAudioRepeatMode;
}

void AppViewModel::setWebDavAudioRepeatMode(const QString& value)
{
    const auto normalizedMode = value.compare(QStringLiteral("one"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("one")
        : value.compare(QStringLiteral("all"), Qt::CaseInsensitive) == 0
            ? QStringLiteral("all")
            : QStringLiteral("off");
    if (m_webDavAudioRepeatMode == normalizedMode) {
        return;
    }
    m_webDavAudioRepeatMode = normalizedMode;
    emit webDavAudioRepeatModeChanged();
    AppLogger::info(QStringLiteral("webdav"),
                    QStringLiteral("Audio repeat mode changed to %1").arg(m_webDavAudioRepeatMode));
}

void AppViewModel::setWebDavDisplayMode(const QString& value)
{
    const auto normalizedMode = value.compare(QStringLiteral("video"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("video")
        : value.compare(QStringLiteral("audio"), Qt::CaseInsensitive) == 0
            ? QStringLiteral("audio")
            : QStringLiteral("default");
    if (m_webDavDisplayMode == normalizedMode) {
        if (normalizedMode == QStringLiteral("audio") &&
            !m_webDavAudioPlaybackActive && m_currentView == QStringLiteral("webdav") &&
            !m_webDavAudioQueue.empty()) {
            startWebDavAudioPlayback();
        }
        return;
    }

    if (m_webDavAudioPlaybackActive && normalizedMode != QStringLiteral("audio")) {
        clearWebDavAudioPlayback();
    }
    m_webDavDisplayMode = normalizedMode;
    m_webDavItems.setDisplayMode(m_webDavDisplayMode);
    m_webDav.syncSectionFromLegacyDisplayMode(m_webDavDisplayMode);
    rebuildWebDavAudioQueue(m_webDavDirectoryItems);
    emit webDavDisplayModeChanged();
    if (m_webDavDisplayMode == QStringLiteral("audio") &&
        m_currentWebDavCard && m_currentView == QStringLiteral("webdav") &&
        !m_webDavAudioQueue.empty()) {
        startWebDavAudioPlayback();
    }
    AppLogger::info(QStringLiteral("webdav"),
                    QStringLiteral("Display mode changed to %1").arg(m_webDavDisplayMode));
}

QString AppViewModel::defaultDownloadDirectory() const
{
    return m_defaultDownloadDirectory;
}

QString AppViewModel::m3u8sContainerFormat() const
{
    return m_m3u8sContainerFormat;
}

void AppViewModel::setM3u8sContainerFormat(const QString& value)
{
    const auto normalized = normalizedM3u8sContainerFormat(value);
    if (m_m3u8sContainerFormat == normalized) {
        return;
    }
    m_m3u8sContainerFormat = normalized;
    m_repository.setM3u8sContainerFormat(normalized);
    emit m3u8sSettingsChanged();
}

bool AppViewModel::webDavShowM3u8sIdentifier() const
{
    return m_webDavShowM3u8sIdentifier;
}

void AppViewModel::setWebDavShowM3u8sIdentifier(bool enabled)
{
    if (m_webDavShowM3u8sIdentifier == enabled) {
        return;
    }
    m_webDavShowM3u8sIdentifier = enabled;
    m_repository.setWebDavShowM3u8sIdentifier(enabled);
    m_webDav.setM3u8sVisibility(m_webDavShowM3u8sIdentifier, m_webDavShowM3u8sSourceFileName);
    emit webDavDisplaySettingsChanged();
}

bool AppViewModel::webDavShowM3u8sSourceFileName() const
{
    return m_webDavShowM3u8sSourceFileName;
}

void AppViewModel::setWebDavShowM3u8sSourceFileName(bool enabled)
{
    if (m_webDavShowM3u8sSourceFileName == enabled) {
        return;
    }
    m_webDavShowM3u8sSourceFileName = enabled;
    m_repository.setWebDavShowM3u8sSourceFileName(enabled);
    m_webDav.setM3u8sVisibility(m_webDavShowM3u8sIdentifier, m_webDavShowM3u8sSourceFileName);
    emit webDavDisplaySettingsChanged();
}

void AppViewModel::setDefaultDownloadDirectory(const QString& value)
{
    if (m_defaultDownloadDirectory == value) {
        return;
    }
    m_defaultDownloadDirectory = value;
    m_repository.setDefaultDownloadDirectory(value);
    emit defaultDownloadDirectoryChanged();
}

TransferTaskListModel* AppViewModel::transferTasks()
{
    return m_transferManager.tasks();
}

TransferTaskListModel* AppViewModel::transferDetailTasks()
{
    return m_transferManager.detailTasks();
}

QString AppViewModel::transferDetailFilter() const
{
    return m_transferDetailFilter;
}

void AppViewModel::setTransferDetailFilter(const QString& value)
{
    m_transferManager.detailTasks()->setStatusFilter(value);
    const auto normalized = m_transferManager.detailTasks()->statusFilter();
    if (m_transferDetailFilter == normalized) {
        return;
    }
    m_transferDetailFilter = normalized;
    emit transferDetailFilterChanged();
}

QString AppViewModel::selectedTransferGroupId() const
{
    return m_transferManager.selectedGroupId();
}

QString AppViewModel::selectedTransferGroupTitle() const
{
    return m_transferManager.selectedGroupTitle();
}

int AppViewModel::activeTransferCount() const
{
    return m_transferManager.activeCount();
}

int AppViewModel::completedTransferCount() const
{
    return m_transferManager.completedCount();
}

int AppViewModel::failedTransferCount() const
{
    return m_transferManager.failedCount();
}

qint64 AppViewModel::transferBytesPerSecond() const
{
    return m_transferManager.bytesPerSecond();
}

qint64 AppViewModel::transferAverageBytesPerSecond() const
{
    return m_transferManager.averageBytesPerSecond();
}

qint64 AppViewModel::transferDownloadBytesPerSecond() const
{
    return m_transferManager.downloadBytesPerSecond();
}

qint64 AppViewModel::transferUploadBytesPerSecond() const
{
    return m_transferManager.uploadBytesPerSecond();
}

qint64 AppViewModel::transferAverageDownloadBytesPerSecond() const
{
    return m_transferManager.averageDownloadBytesPerSecond();
}

qint64 AppViewModel::transferAverageUploadBytesPerSecond() const
{
    return m_transferManager.averageUploadBytesPerSecond();
}

qint64 AppViewModel::transferRemainingBytes() const
{
    return m_transferManager.remainingBytes();
}

// Direction split for the remaining-bytes summary tile: the QML tile rotates
// between download and upload when both directions have unfinished tasks.
qint64 AppViewModel::transferRemainingUploadBytes() const
{
    return m_transferManager.remainingBytesForDirection(QStringLiteral("upload"));
}

bool AppViewModel::transferHasActiveDownloads() const
{
    return m_transferManager.hasActiveDirection(QStringLiteral("download"));
}

bool AppViewModel::transferHasActiveUploads() const
{
    return m_transferManager.hasActiveDirection(QStringLiteral("upload"));
}

QString AppViewModel::playbackHttpUsername() const
{
    return m_playbackHttpUsername;
}

QString AppViewModel::playbackHttpPassword() const
{
    return m_playbackHttpPassword;
}

bool AppViewModel::playbackAllowInsecureTls() const
{
    return m_playbackAllowInsecureTls;
}

bool AppViewModel::editingServices() const
{
    return m_editingServices;
}

void AppViewModel::setEditingServices(bool value)
{
    if (m_editingServices == value) {
        return;
    }
    m_editingServices = value;
    emit editingServicesChanged();
}

bool AppViewModel::minimizeToTray() const
{
    return m_repository.minimizeToTray();
}

void AppViewModel::setMinimizeToTray(bool value)
{
    if (minimizeToTray() == value) {
        return;
    }
    m_repository.setMinimizeToTray(value);
    emit minimizeToTrayChanged();
}

QString AppViewModel::themeMode() const
{
    return m_themeMode;
}

void AppViewModel::setThemeMode(const QString& value)
{
    const auto normalized = normalizedTheme(value);
    if (m_themeMode == normalized) {
        return;
    }
    const auto previousEffective = effectiveTheme();
    m_themeMode = normalized;
    m_repository.setThemeMode(m_themeMode);
    emit themeModeChanged();
    if (effectiveTheme() != previousEffective) {
        emit effectiveThemeChanged();
    }
}

QString AppViewModel::effectiveTheme() const
{
    return m_themeMode == QStringLiteral("system") ? systemTheme() : m_themeMode;
}

QString AppViewModel::languageMode() const
{
    return m_languageMode;
}

void AppViewModel::setLanguageMode(const QString& value)
{
    const auto normalized = normalizedLanguage(value);
    if (m_languageMode == normalized) {
        return;
    }
    m_languageMode = normalized;
    m_repository.setLanguageMode(m_languageMode);
    ++m_translationRevision;
    emit languageModeChanged();
    emit translationsChanged();
    emit missedScheduledPlaybackTasksChanged();
    emit embyRecommendationSettingsChanged();
}

QStringList AppViewModel::interfaceFontFamilies() const
{
    return m_interfaceFontFamilies;
}

QString AppViewModel::interfaceFontFamily() const
{
    return m_interfaceFontFamily;
}

void AppViewModel::setInterfaceFontFamily(const QString& family)
{
    if (!family.isEmpty() && !m_interfaceFontFamilies.contains(family)) {
        return;
    }
    if (family != m_repository.interfaceFontFamily()) {
        m_repository.setInterfaceFontFamily(family);
    }
    if (m_interfaceFontFamily == family) {
        return;
    }
    m_interfaceFontFamily = family;
    AppLogger::info(QStringLiteral("appearance"), QStringLiteral("Interface font changed to %1")
        .arg(family.isEmpty() ? QStringLiteral("system default") : family));
    emit interfaceFontChanged();
}

QFont AppViewModel::interfaceFont() const
{
    QFont font;
    if (!m_interfaceFontFamily.isEmpty()) {
        font.setFamily(m_interfaceFontFamily);
    }
    return font;
}

QString AppViewModel::embyHomeLayout() const
{
    return normalizedMediaHomeLayout(m_repository.embyHomeLayout());
}

void AppViewModel::setEmbyHomeLayout(const QString& value)
{
    const auto normalized = normalizedMediaHomeLayout(value);
    if (embyHomeLayout() == normalized) {
        return;
    }
    m_repository.setEmbyHomeLayout(normalized);
    emit embyHomeLayoutChanged();
}

QVariantList AppViewModel::embyRecommendationGenreOptions() const
{
    auto genres = m_repository.embyRecommendationAvailableGenres();
    const auto excludedGenres = m_repository.embyRecommendationExcludedGenres();
    for (const auto& genre : excludedGenres) {
        if (!genres.contains(genre, Qt::CaseInsensitive)) {
            genres.append(genre);
        }
    }
    std::sort(genres.begin(), genres.end(), [](const QString& left, const QString& right) {
        return left.localeAwareCompare(right) < 0;
    });

    QVariantList options;
    options.reserve(genres.size());
    for (const auto& genre : genres) {
        options.append(QVariantMap {
            { QStringLiteral("name"), genre },
            { QStringLiteral("excluded"), excludedGenres.contains(genre, Qt::CaseInsensitive) },
        });
    }
    return options;
}

bool AppViewModel::embyRecommendationGenresLoading() const
{
    return m_embyRecommendationGenresLoading;
}

void AppViewModel::setEmbyRecommendationGenreExcluded(const QString& genre, bool excluded)
{
    const auto normalized = genre.trimmed();
    if (normalized.isEmpty()) {
        return;
    }

    auto excludedGenres = m_repository.embyRecommendationExcludedGenres();
    const auto existingIndex = excludedGenres.indexOf(normalized, 0, Qt::CaseInsensitive);
    if (excluded && existingIndex < 0) {
        excludedGenres.append(normalized);
    } else if (!excluded && existingIndex >= 0) {
        excludedGenres.removeAt(existingIndex);
    } else {
        return;
    }
    m_repository.setEmbyRecommendationExcludedGenres(excludedGenres);
    applyEmbyRecommendationFilter();
    emit embyRecommendationSettingsChanged();
}

bool AppViewModel::embyRecommendationRefreshing() const
{
    return m_embyRecommendationRefreshing;
}

QString AppViewModel::embyRecommendationRefreshStatus() const
{
    if (m_embyRecommendationStatus == QStringLiteral("refreshing")) {
        return trText(QStringLiteral("recommendations.refreshing"));
    }
    if (m_embyRecommendationStatus == QStringLiteral("queued")) {
        return trText(QStringLiteral("recommendations.refreshQueued"));
    }
    if (m_embyRecommendationStatus == QStringLiteral("failed")) {
        return trText(QStringLiteral("recommendations.refreshFailed"));
    }
    if (m_embyRecommendationUpdatedAt.isValid()) {
        return trText(QStringLiteral("recommendations.lastUpdated"))
            .arg(QLocale(effectiveLanguage(m_languageMode))
                     .toString(m_embyRecommendationUpdatedAt.toLocalTime(), QLocale::ShortFormat));
    }
    return trText(QStringLiteral("recommendations.dailyRefresh"));
}

QString AppViewModel::currentVersion() const
{
    return QString::fromLatin1(VIBEPLAYER_VERSION);
}

QString AppViewModel::updateChannel() const
{
    const auto value = m_repository.updateChannel().toLower();
    return UpdateService::channelFromString(value).has_value() ? value : QStringLiteral("stable");
}

void AppViewModel::setUpdateChannel(const QString& value)
{
    const auto channel = UpdateService::channelFromString(value);
    if (!channel || updateChannel() == UpdateService::channelToString(*channel)) return;
    m_repository.setUpdateChannel(UpdateService::channelToString(*channel));
    m_latestUpdateVersion.clear();
    m_latestUpdateNotes.clear();
    m_updateAvailable = false;
    emit updateSettingsChanged();
    emit updateStateChanged();
    checkForUpdates();
}

bool AppViewModel::automaticUpdateCheck() const
{
    return m_repository.automaticUpdateCheck();
}

void AppViewModel::setAutomaticUpdateCheck(bool value)
{
    if (automaticUpdateCheck() == value) return;
    m_repository.setAutomaticUpdateCheck(value);
    emit updateSettingsChanged();
    if (value) checkForUpdates();
}

bool AppViewModel::updateChecking() const { return m_updateChecking; }
bool AppViewModel::updateDownloading() const { return m_updateDownloading; }
double AppViewModel::updateDownloadProgress() const { return m_updateDownloadProgress; }
bool AppViewModel::updateAvailable() const { return m_updateAvailable; }
bool AppViewModel::updateVersionValid() const { return m_updateVersionValid; }
QString AppViewModel::latestUpdateVersion() const { return m_latestUpdateVersion; }
QString AppViewModel::latestUpdateNotes() const { return m_latestUpdateNotes; }

QString AppViewModel::latestUpdatePublishedAt() const
{
    return m_latestUpdatePublishedAt.isValid()
        ? QLocale(effectiveLanguage(m_languageMode)).toString(m_latestUpdatePublishedAt.toLocalTime(), QLocale::ShortFormat)
        : QString {};
}

QString AppViewModel::updateStatus() const { return m_updateStatus; }

QString AppViewModel::updateLastCheckedAt() const
{
    const auto value = m_repository.updateLastCheckedAt();
    return value.isValid()
        ? QLocale(effectiveLanguage(m_languageMode)).toString(value.toLocalTime(), QLocale::ShortFormat)
        : QString {};
}

QVariantList AppViewModel::updateAssets() const
{
    QVariantList result;
    for (const auto& asset : m_updateAssets) {
        result.append(QVariantMap {
            { QStringLiteral("name"), asset.name },
            { QStringLiteral("size"), asset.size },
            { QStringLiteral("preferred"), asset.preferred },
            { QStringLiteral("checksumAvailable"), asset.checksumAvailable },
        });
    }
    return result;
}

void AppViewModel::checkForUpdates()
{
    if (m_updateChecking) return;
    const auto parsedChannel = UpdateService::channelFromString(updateChannel());
    const auto current = UpdateService::parseVersion(currentVersion());
    if (!parsedChannel) return;
    m_updateVersionValid = current.has_value();
    const SemVersion currentVersion = current.value_or(SemVersion {});
    if (!m_updateVersionValid) m_updateStatus = QStringLiteral("Development build: update can be viewed but not installed");
    m_updateChecking = true;
    if (m_updateVersionValid) m_updateStatus = QStringLiteral("Checking for updates...");
    emit updateStateChanged();
    m_updateService.check(*parsedChannel, currentVersion, m_repository.updateEtag());
}

void AppViewModel::downloadUpdate(const QString& assetName)
{
    if (!m_updateVersionValid) return;
    const auto it = std::find_if(m_updateAssets.cbegin(), m_updateAssets.cend(), [&assetName](const auto& asset) {
        return asset.name == assetName;
    });
    if (it == m_updateAssets.cend()) return;
    m_updateService.download(*it);
}

void AppViewModel::cancelUpdateDownload()
{
    m_updateService.cancelDownload();
}

QString AppViewModel::jellyfinHomeLayout() const
{
    return normalizedMediaHomeLayout(m_repository.jellyfinHomeLayout());
}

void AppViewModel::setJellyfinHomeLayout(const QString& value)
{
    const auto normalized = normalizedMediaHomeLayout(value);
    if (jellyfinHomeLayout() == normalized) {
        return;
    }
    m_repository.setJellyfinHomeLayout(normalized);
    emit jellyfinHomeLayoutChanged();
}

QString AppViewModel::playerLayout() const
{
    return normalizedPlayerLayout(m_repository.playerLayout());
}

void AppViewModel::setPlayerLayout(const QString& value)
{
    const auto normalized = normalizedPlayerLayout(value);
    if (playerLayout() == normalized) {
        return;
    }
    m_repository.setPlayerLayout(normalized);
    emit playerLayoutChanged();
}

int AppViewModel::playerVolume() const
{
    return m_repository.playerVolume();
}

void AppViewModel::setPlayerVolume(int volume)
{
    const int normalized = std::clamp(volume, 0, 100);
    if (playerVolume() == normalized) return;
    m_repository.setPlayerVolume(normalized);
    emit playerVolumeChanged();
}

bool AppViewModel::preferVulkanVideoOutput() const
{
    return m_repository.preferVulkanVideoOutput();
}

void AppViewModel::setPreferVulkanVideoOutput(bool enabled)
{
    if (preferVulkanVideoOutput() == enabled) {
        return;
    }
    m_repository.setPreferVulkanVideoOutput(enabled);
    emit preferVulkanVideoOutputChanged();
}

QString AppViewModel::videoOutputMemory() const
{
    return m_repository.videoOutputMemory();
}

void AppViewModel::setVideoOutputMemory(const QString& memory)
{
    if (videoOutputMemory() == memory) {
        return;
    }
    m_repository.setVideoOutputMemory(memory);
    emit videoOutputMemoryChanged();
}

namespace {
QStringList normalizedPlayerHudMetrics(const QStringList& metrics)
{
    static const QStringList canonicalOrder {
        QStringLiteral("fps"),
        QStringLiteral("network"),
        QStringLiteral("cpu"),
        QStringLiteral("gpu"),
        QStringLiteral("cache"),
        QStringLiteral("bitrate"),
        QStringLiteral("clock"),
    };
    QSet<QString> requested;
    for (const auto& entry : metrics) {
        const auto trimmed = entry.trimmed().toLower();
        if (!trimmed.isEmpty()) {
            requested.insert(trimmed);
        }
    }
    QStringList result;
    for (const auto& key : canonicalOrder) {
        if (requested.contains(key)) {
            result.push_back(key);
        }
    }
    return result;
}
} // namespace

QStringList AppViewModel::playerHudMetrics() const
{
    return normalizedPlayerHudMetrics(m_repository.playerHudMetrics());
}

void AppViewModel::setPlayerHudMetrics(const QStringList& metrics)
{
    const auto normalized = normalizedPlayerHudMetrics(metrics);
    if (playerHudMetrics() == normalized) {
        return;
    }
    m_repository.setPlayerHudMetrics(normalized);
    emit playerHudMetricsChanged();
    syncSystemPerformanceMonitor();
}

bool AppViewModel::playerHudMetricEnabled(const QString& key) const
{
    return playerHudMetrics().contains(key.trimmed().toLower());
}

void AppViewModel::togglePlayerHudMetric(const QString& key)
{
    const auto normalizedKey = key.trimmed().toLower();
    auto current = playerHudMetrics();
    if (current.contains(normalizedKey)) {
        current.removeAll(normalizedKey);
    } else {
        current.push_back(normalizedKey);
    }
    setPlayerHudMetrics(current);
}

void AppViewModel::resetPlayerHudMetrics()
{
    setPlayerHudMetrics({ QStringLiteral("fps"), QStringLiteral("network") });
}

bool AppViewModel::playerHudAlwaysVisible() const
{
    return m_repository.playerHudAlwaysVisible();
}

void AppViewModel::setPlayerHudAlwaysVisible(bool enabled)
{
    if (playerHudAlwaysVisible() == enabled) {
        return;
    }
    m_repository.setPlayerHudAlwaysVisible(enabled);
    emit playerSettingsChanged();
}

bool AppViewModel::playerHardwareDecoding() const
{
    return m_repository.playerHardwareDecoding();
}

void AppViewModel::setPlayerHardwareDecoding(bool enabled)
{
    if (playerHardwareDecoding() == enabled) {
        return;
    }
    m_repository.setPlayerHardwareDecoding(enabled);
    emit playerSettingsChanged();
}

bool AppViewModel::playerSmoothInterpolation() const
{
    return m_repository.playerSmoothInterpolation();
}

void AppViewModel::setPlayerSmoothInterpolation(bool enabled)
{
    if (playerSmoothInterpolation() == enabled) {
        return;
    }
    m_repository.setPlayerSmoothInterpolation(enabled);
    emit playerSettingsChanged();
}

double AppViewModel::playerSubtitleScale() const
{
    return m_repository.playerSubtitleScale();
}

void AppViewModel::setPlayerSubtitleScale(double scale)
{
    const auto normalized = std::isfinite(scale) ? std::clamp(std::round(scale * 20.0) / 20.0, 0.6, 2.0) : 1.0;
    if (std::abs(playerSubtitleScale() - normalized) < 0.005) {
        return;
    }
    m_repository.setPlayerSubtitleScale(normalized);
    emit playerSettingsChanged();
}

bool AppViewModel::playerShowRemainingTime() const
{
    return m_repository.playerShowRemainingTime();
}

void AppViewModel::setPlayerShowRemainingTime(bool enabled)
{
    if (playerShowRemainingTime() == enabled) {
        return;
    }
    m_repository.setPlayerShowRemainingTime(enabled);
    emit playerSettingsChanged();
}

double AppViewModel::systemCpuUsagePercent() const
{
    return m_systemPerformanceMonitor.cpuUsagePercent();
}

double AppViewModel::systemGpuUsagePercent() const
{
    return m_systemPerformanceMonitor.gpuUsagePercent();
}

void AppViewModel::setPlayerSystemMetricsActive(bool active)
{
    if (m_playerSystemMetricsActive == active) {
        return;
    }
    m_playerSystemMetricsActive = active;
    syncSystemPerformanceMonitor();
}

void AppViewModel::syncSystemPerformanceMonitor()
{
    const bool inVideoPlayer = m_currentView == QStringLiteral("player") && !webDavAudioPlaybackActive();
    const auto metrics = playerHudMetrics();
    const bool wantCpu = inVideoPlayer && (m_playerSystemMetricsActive || metrics.contains(QStringLiteral("cpu")));
    const bool wantGpu = inVideoPlayer && (m_playerSystemMetricsActive || metrics.contains(QStringLiteral("gpu")));
    m_systemPerformanceMonitor.setSampleCpu(wantCpu);
    m_systemPerformanceMonitor.setSampleGpu(wantGpu);
    m_systemPerformanceMonitor.setActive(wantCpu || wantGpu);
}

int AppViewModel::serviceCardSizePercent() const
{
    return m_repository.serviceCardSizePercent();
}

void AppViewModel::setServiceCardSizePercent(int value)
{
    const auto normalized = std::clamp(value, 50, 150);
    if (serviceCardSizePercent() == normalized) {
        return;
    }
    m_repository.setServiceCardSizePercent(normalized);
    emit serviceCardSizePercentChanged();
}

bool AppViewModel::pageTransitionsEnabled() const
{
    return m_repository.pageTransitionsEnabled();
}

void AppViewModel::setPageTransitionsEnabled(bool value)
{
    if (pageTransitionsEnabled() == value) {
        return;
    }
    m_repository.setPageTransitionsEnabled(value);
    emit pageTransitionsEnabledChanged();
}

int AppViewModel::translationRevision() const
{
    return m_translationRevision;
}

bool AppViewModel::loading() const
{
    return m_loading || m_iptvImportRunning;
}

QString AppViewModel::loadingServiceCardId() const
{
    if (!m_loading || m_currentView != QStringLiteral("services") || !m_pendingServiceCard) {
        return {};
    }
    return m_pendingServiceCard->server.id;
}

bool AppViewModel::episodeSwitching() const
{
    return m_episodeSwitching;
}

bool AppViewModel::homeLoading() const
{
    return m_homeLoadingRequests > 0;
}

bool AppViewModel::libraryItemsLoading() const
{
    return m_libraryItemsLoading;
}

QString AppViewModel::serverSearchText() const
{
    return m_serverSearchText;
}

void AppViewModel::setServerSearchText(const QString& value)
{
    if (m_serverSearchText == value) {
        return;
    }
    m_serverSearchText = value;
    emit serverSearchChanged();
}

QString AppViewModel::activeServerSearchTerm() const
{
    return m_activeServerSearchTerm;
}

bool AppViewModel::serverSearchAvailable() const
{
    return m_session
        && (m_session->server.serviceType == ServiceType::Emby
            || m_session->server.serviceType == ServiceType::Jellyfin);
}

bool AppViewModel::serverSearchLoading() const
{
    return m_serverSearchLoading;
}

bool AppViewModel::serverSearchHasMore() const
{
    return m_serverSearchHasMore;
}

bool AppViewModel::loggedIn() const
{
    return m_session.has_value();
}

QString AppViewModel::currentUser() const
{
    if (m_navidrome.active()) return m_navidrome.server().username;
    return m_session ? m_session->username : m_currentIptvPlaylist ? QStringLiteral("IPTV") : QString {};
}

QString AppViewModel::currentServerName() const
{
    if (m_navidrome.active()) return m_navidrome.server().name;
    return m_session ? m_session->server.name
        : m_currentIptvCard ? m_currentIptvCard->server.name
        : m_currentWebDavCard ? m_currentWebDavCard->server.name
        : QString {};
}

QString AppViewModel::currentLibraryName() const
{
    if (!m_currentMediaParentName.isEmpty()) {
        return m_currentMediaParentName;
    }
    return m_currentLibrary ? m_currentLibrary->name : QString {};
}

QString AppViewModel::currentView() const
{
    return m_currentView;
}

QString AppViewModel::errorMessage() const
{
    return m_errorMessage;
}

bool AppViewModel::hasError() const
{
    return !m_errorMessage.isEmpty();
}

QString AppViewModel::errorTitle() const
{
    return trText(m_errorPresentation.titleKey.isEmpty()
        ? QStringLiteral("dialog.errorTitle")
        : m_errorPresentation.titleKey);
}

QString AppViewModel::errorSummary() const
{
    if (m_errorMessage.isEmpty()) {
        return {};
    }
    return trText(m_errorPresentation.summaryKey);
}

QString AppViewModel::errorHint() const
{
    if (m_errorMessage.isEmpty()) {
        return {};
    }
    return trText(m_errorPresentation.hintKey);
}

QString AppViewModel::errorDetails() const
{
    return m_errorPresentation.details;
}

bool AppViewModel::errorDetailsAvailable() const
{
    return !m_errorPresentation.details.isEmpty();
}

QString AppViewModel::selectedItemId() const
{
    return m_selectedItem ? m_selectedItem->id : QString {};
}

QString AppViewModel::selectedItemName() const
{
    return m_selectedItem ? m_selectedItem->name : QString {};
}

QString AppViewModel::selectedItemSeriesName() const
{
    return m_selectedItem ? m_selectedItem->seriesName : QString {};
}

QString AppViewModel::selectedItemType() const
{
    return m_selectedItem ? m_selectedItem->itemType : QString {};
}

QString AppViewModel::selectedItemOverview() const
{
    return m_selectedItem ? m_selectedItem->overview : QString {};
}

QString AppViewModel::selectedItemImageUrl() const
{
    if (!m_selectedItem) {
        return {};
    }
    return m_selectedItem->imageUrl.isEmpty() ? m_selectedItem->seriesImageUrl : m_selectedItem->imageUrl;
}

QString AppViewModel::selectedItemLogoUrl() const
{
    return m_selectedItem ? m_selectedItem->logoImageUrl : QString {};
}

QString AppViewModel::selectedItemBackdropUrl() const
{
    const auto urls = selectedItemBackdropUrls();
    return urls.isEmpty() ? QString {} : urls.front();
}

QStringList AppViewModel::selectedItemBackdropUrls() const
{
    if (!m_selectedItem) {
        return {};
    }
    if (!m_selectedItem->backdropImageUrls.isEmpty()) {
        return m_selectedItem->backdropImageUrls;
    }
    if (isEpisodeItem(*m_selectedItem)) {
        return m_selectedItem->seriesImageUrl.isEmpty()
            ? QStringList {}
            : QStringList { m_selectedItem->seriesImageUrl };
    }
    return m_selectedItem->imageUrl.isEmpty()
        ? QStringList {}
        : QStringList { m_selectedItem->imageUrl };
}

QString AppViewModel::selectedItemMeta() const
{
    return m_selectedItem ? itemMeta(*m_selectedItem) : QString {};
}

namespace {
QVariantList streamRows(const MediaStreamInfo& stream)
{
    QVariantList rows;
    const auto add = [&](const QString& label, const QString& value) {
        if (!value.trimmed().isEmpty()) rows.append(QVariantMap{{"label", label}, {"value", value}});
    };
    const auto flag = [&](const QString& label, std::optional<bool> value) {
        if (value) rows.append(QVariantMap{{"label", label}, {"flag", *value}});
    };
    add("stream.title", stream.displayTitle.isEmpty() ? stream.title : stream.displayTitle);
    if (!stream.displayTitle.isEmpty() && stream.title != stream.displayTitle)
        add("stream.embedded", stream.title);
    if (!stream.video) add("settings.language", stream.language);
    add("player.codec", stream.codec);
    if (stream.width > 0 && stream.height > 0)
        add("player.resolution", QStringLiteral("%1 × %2").arg(stream.width).arg(stream.height));
    if (stream.frameRate > 0 && std::isfinite(stream.frameRate))
        add("player.frameRate", QString::number(stream.frameRate, 'g', 5) + " fps");
    if (stream.bitRate >= 1'000'000)
        add("player.bitrate", QString::number(stream.bitRate / 1'000'000.0, 'g', 4) + " Mbps");
    else if (stream.bitRate > 0)
        add("player.bitrate", QString::number(stream.bitRate / 1000.0, 'g', 4) + " kbps");
    add("stream.range", stream.range);
    add("stream.profile", stream.profile);
    if (stream.level > 0 && std::isfinite(stream.level)) add("stream.level", QString::number(stream.level));
    add("stream.aspect", stream.aspectRatio);
    add("stream.primaries", stream.primaries);
    add("stream.space", stream.colorSpace);
    add("stream.transfer", stream.transfer);
    if (stream.bitDepth > 0) add("stream.depth", QString::number(stream.bitDepth) + " bit");
    add("stream.pixel", stream.pixelFormat);
    add("stream.layout", stream.layout);
    if (stream.channels > 0) add("stream.channels", QString::number(stream.channels));
    if (stream.sampleRate > 0) add("stream.sampleRate", QString::number(stream.sampleRate) + " Hz");
    if (rows.isEmpty()) return {};
    flag("stream.interlaced", stream.interlaced);
    if (!stream.video) flag("stream.external", stream.external);
    return rows;
}
}

QVariantMap AppViewModel::detailInfo() const
{
    if (!m_selectedItem) return {};
    const auto& item = *m_selectedItem;
    const bool series = isSeriesItem(item);
    const auto& target = series ? m_seriesTarget : m_selectedItem;
    QStringList directors;
    QStringList cast;
    for (const auto& person : item.peopleList) {
        if (person.type.compare("Director", Qt::CaseInsensitive) == 0 && directors.size() < 2)
            directors << person.name;
        if (person.type.compare("Actor", Qt::CaseInsensitive) == 0 && cast.size() < 3)
            cast << person.name;
    }
    int total = -1;
    int watched = 0;
    const bool fullCount = series && item.episodeCount > 0 && item.unplayedCount >= 0
                           && item.unplayedCount <= item.episodeCount;
    if (fullCount) {
        total = item.episodeCount;
        watched = total - item.unplayedCount;
    } else if (selectedItemHasSeriesEpisodes()) {
        total = m_seriesEpisodes.count();
        for (int row = 0; row < total; ++row) {
            const auto episode = m_seriesEpisodes.itemAt(row);
            if (episode && episode->played) ++watched;
        }
    }
    const auto ticks = target ? std::max<qint64>(0, target->playbackPositionTicks) : 0;
    const auto duration = target ? target->runTimeTicks : 0;
    const auto position = duration > 0 && ticks >= duration ? 0 : ticks;
    QVariantList cards;
    qsizetype maxRows = 0;
    if (target) {
        QVariantList audio;
        for (const auto& stream : target->streams) {
            const auto rows = streamRows(stream);
            if (rows.isEmpty()) continue;
            maxRows = std::max(maxRows, rows.size());
            const QVariantMap card{{"video", stream.video}, {"isDefault", stream.isDefault}, {"rows", rows}};
            if (stream.video) cards.append(card);
            else if (stream.isDefault) audio.prepend(card);
            else audio.append(card);
        }
        cards.append(audio);
    }
    return {
        {"original", item.originalTitle == item.name ? QString {} : item.originalTitle},
        {"rating", item.communityRating},
        {"directors", directors.join(", ")},
        {"cast", cast.join(", ")},
        {"badges", target ? target->streamBadges : QStringList {}},
        {"streams", cards},
        {"streamRowCount", maxRows},
        {"favorite", item.favorite},
        {"played", item.played},
        {"pending", m_flagRequestGeneration == m_episodeDetailRequestGeneration},
        {"playable", target.has_value()},
        {"episode", series && target ? formatSeasonEpisode(target->parentIndexNumber, target->indexNumber) : QString {}},
        {"targetId", target ? target->id : QString {}},
        {"position", position / 10'000'000},
        {"duration", duration / 10'000'000},
        {"resume", position > 0 || (series && watched > 0 && watched < total)},
        {"fullCount", fullCount},
        {"watched", watched},
        {"total", total}
    };
}

QString AppViewModel::selectedItemSeasonEpisode() const
{
    return m_selectedItem ? formatSeasonEpisode(m_selectedItem->parentIndexNumber, m_selectedItem->indexNumber) : QString {};
}

QString AppViewModel::selectedItemPeople() const
{
    return m_selectedItem ? m_selectedItem->people : QString {};
}

PersonListModel* AppViewModel::selectedItemPeopleModel()
{
    return &m_selectedPeople;
}

double AppViewModel::selectedItemPlayedPercentage() const
{
    return m_selectedItem ? m_selectedItem->playedPercentage : 0.0;
}

bool AppViewModel::selectedItemIsSeries() const
{
    return m_selectedItem ? isSeriesItem(*m_selectedItem) : false;
}

bool AppViewModel::selectedItemHasSeriesEpisodes() const
{
    return m_selectedItem ? hasSeriesEpisodes(*m_selectedItem) : false;
}

QString AppViewModel::selectedSeasonId() const
{
    return m_selectedSeason ? m_selectedSeason->id : QString {};
}

QString AppViewModel::selectedSeasonName() const
{
    return m_selectedSeason ? m_selectedSeason->name : QString {};
}

QUrl AppViewModel::currentPlaybackUrl() const
{
    return m_currentPlaybackUrl;
}

bool AppViewModel::localEncryptedPlayback() const
{
    return m_playbackOrigin == PlaybackOrigin::Local && !m_encryptedHlsPlaybackSessionId.isEmpty();
}

qint64 AppViewModel::encryptedRemoteSpeed() const
{
    return m_encryptedHlsPlaybackProxy.remoteBytesPerSecond(m_encryptedHlsPlaybackSessionId);
}

double AppViewModel::currentPlaybackStartSeconds() const
{
    return m_currentPlaybackStartSeconds;
}

int AppViewModel::currentPlaybackSubtitleStreamIndex() const
{
    return m_currentPlaybackSubtitleStreamIndex;
}

ServiceCardListModel* AppViewModel::services()
{
    return &m_services;
}

ServiceCardListModel* AppViewModel::privacyCards()
{
    return &m_privacyCards;
}

bool AppViewModel::privacyMode() const
{
    return m_privacyMode;
}

bool AppViewModel::privacyPinConfigured() const
{
    return m_repository.privacyPinConfigured();
}

MediaLibraryListModel* AppViewModel::libraries()
{
    return &m_libraries;
}

MediaItemListModel* AppViewModel::continueItems()
{
    return &m_continueItems;
}

MediaItemListModel* AppViewModel::recommendedItems()
{
    return &m_recommendedItems;
}

MediaItemListModel* AppViewModel::items()
{
    return &m_items;
}

MediaItemListModel* AppViewModel::serverSearchResults()
{
    return &m_serverSearchResults;
}

MediaItemListModel* AppViewModel::seriesSeasons()
{
    return &m_seriesSeasons;
}

MediaItemListModel* AppViewModel::seriesEpisodes()
{
    return &m_seriesEpisodes;
}

DailyUsageStatsListModel* AppViewModel::usageStats()
{
    return &m_usageStats;
}

PlaybackHistoryListModel* AppViewModel::globalPlaybackHistory()
{
    return &m_globalPlaybackHistory;
}

QString AppViewModel::globalHistoryFilter() const
{
    return m_globalHistoryFilter;
}

void AppViewModel::setGlobalHistoryFilter(const QString& value)
{
    const auto normalized = value.trimmed().isEmpty() ? QStringLiteral("All") : value.trimmed();
    if (m_globalHistoryFilter.compare(normalized, Qt::CaseInsensitive) == 0) {
        return;
    }
    m_globalHistoryFilter = normalized;
    emit globalHistoryFilterChanged();
    loadGlobalHistoryPage(HistoryLoad::Replace);
}

PlaybackHistoryFilter AppViewModel::historyFilter() const
{
    auto filter = m_historyFilter;
    if (m_historyRange > 0) filter.from = QDate::currentDate().addDays(1 - m_historyRange);
    return filter;
}

bool AppViewModel::setHistoryFilters(int status, int days, const QString& from, const QString& through)
{
    using Status = PlaybackHistoryFilter::Status;
    if (status < 0 || status > static_cast<int>(Status::NoProgress)) return false;
    if (days != -1 && days != 0 && days != 1 && days != 7 && days != 30) return false;
    const auto first = days == -1 ? QDate::fromString(from, Qt::ISODate) : QDate();
    const auto last = days == -1 ? QDate::fromString(through, Qt::ISODate) : QDate();
    if (days == -1 && (!first.isValid() || !last.isValid() || first.toString(Qt::ISODate) != from
        || last.toString(Qt::ISODate) != through || first > last || last > QDate::currentDate())) return false;
    m_historyFilter = {static_cast<Status>(status), first, last};
    m_historyRange = days;
    emit globalHistoryFilterChanged();
    loadGlobalHistoryPage(HistoryLoad::Replace);
    return true;
}

void AppViewModel::resetHistoryFilters()
{
    m_globalHistoryFilter = QStringLiteral("All");
    setHistoryFilters(0, 0, {}, {});
}

bool AppViewModel::globalHistoryHasMore() const
{
    return m_globalHistoryHasMore;
}

bool AppViewModel::globalHistoryLoading() const
{
    return m_globalHistoryLoading;
}

QStringList AppViewModel::globalHistoryDates() const
{
    return m_globalHistoryDates;
}

QString AppViewModel::globalHistoryManagementDate() const
{
    return m_globalHistoryManagementDate;
}

PlaybackHistoryListModel* AppViewModel::globalHistoryDayItems()
{
    return &m_globalHistoryDayItems;
}

bool AppViewModel::globalHistoryManagementLoading() const
{
    return m_globalHistoryManagementLoading;
}

qint64 AppViewModel::historyTotalWatchSeconds() const
{
    return m_historyTotalWatchSeconds;
}

qint64 AppViewModel::historyTotalNetworkBytes() const
{
    return m_historyTotalNetworkBytes;
}

qint64 AppViewModel::historyTotalNetworkBytesIn() const
{
    return m_historyTotalNetworkBytesIn;
}

qint64 AppViewModel::historyTotalNetworkBytesOut() const
{
    return m_historyTotalNetworkBytesOut;
}

qint64 AppViewModel::historyNormalNetworkBytes() const
{
    return m_historyNormalNetworkBytes;
}

qint64 AppViewModel::historyNormalNetworkBytesIn() const
{
    return m_historyNormalNetworkBytesIn;
}

qint64 AppViewModel::historyNormalNetworkBytesOut() const
{
    return m_historyNormalNetworkBytesOut;
}

qint64 AppViewModel::historyKeepAliveNetworkBytes() const
{
    return m_historyKeepAliveNetworkBytes;
}

qint64 AppViewModel::historyKeepAliveNetworkBytesIn() const
{
    return m_historyKeepAliveNetworkBytesIn;
}

qint64 AppViewModel::historyKeepAliveNetworkBytesOut() const
{
    return m_historyKeepAliveNetworkBytesOut;
}

int AppViewModel::historyRetentionDays() const
{
    return m_historyRetentionDays;
}

void AppViewModel::setHistoryRetentionDays(int value)
{
    const auto normalized = qBound(1, value, 3650);
    if (m_historyRetentionDays == normalized) {
        return;
    }
    m_historyRetentionDays = normalized;
    m_repository.setHistoryRetentionDays(m_historyRetentionDays);
    emit historyRetentionChanged();
    m_lastHistoryPruneDate = {};
    pruneHistoryIfDue();
}

void AppViewModel::pruneHistoryIfDue()
{
    const auto today = QDate::currentDate();
    if (m_historyPruning || m_lastHistoryPruneDate == today) {
        return;
    }
    m_historyPruning = true;
    using Result = std::expected<void, QString>;
    auto* watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, watcher, today, days = m_historyRetentionDays]() {
        const auto result = watcher->result();
        watcher->deleteLater();
        m_historyPruning = false;
        if (days != m_historyRetentionDays) {
            pruneHistoryIfDue();
            return;
        }
        if (!result) {
            AppLogger::warning(QStringLiteral("history"), QStringLiteral("Cleanup failed: %1").arg(result.error()));
            if (!m_lastHistoryPruneDate.isValid()) {
                setError(result.error());
            }
            // Leave cleanup due so the next periodic tick retries it.
            m_lastHistoryPruneDate = today.addDays(-1);
        } else {
            m_lastHistoryPruneDate = today;
        }
        refreshUsageStats();
        refreshLinkPlaybackHistory();
        refreshGlobalHistory();
        if (!m_globalHistoryDates.isEmpty()) {
            loadGlobalHistoryManagementDates();
        }
    });
    watcher->setFuture(QtConcurrent::run([path = m_databasePathOverride]() {
        SessionRepository repository(serviceActivationConnectionName(), path);
        return repository.pruneOldHistory();
    }));
}

ScheduledPlaybackTaskListModel* AppViewModel::scheduledPlaybackTasks()
{
    return &m_scheduledPlaybackTasks;
}

ServiceCardListModel* AppViewModel::scheduledEmbySources()
{
    return &m_scheduledEmbySources;
}

QString AppViewModel::scheduledPlaybackStatus() const
{
    return m_scheduledPlaybackManager.status();
}

QString AppViewModel::scheduledPlaybackServerName() const
{
    return m_scheduledPlaybackManager.currentServerName();
}

QString AppViewModel::scheduledPlaybackMediaName() const
{
    return m_scheduledPlaybackManager.currentMediaName();
}

QString AppViewModel::scheduledPlaybackError() const
{
    return m_scheduledPlaybackManager.errorMessage();
}

qint64 AppViewModel::scheduledPlaybackElapsedSeconds() const
{
    return m_scheduledPlaybackManager.elapsedSeconds();
}

qint64 AppViewModel::scheduledPlaybackTargetSeconds() const
{
    return m_scheduledPlaybackManager.targetSeconds();
}

bool AppViewModel::scheduledPlaybackActive() const
{
    return m_scheduledPlaybackManager.active();
}

bool AppViewModel::scheduledPlaybackWaiting() const
{
    return m_scheduledPlaybackManager.waiting();
}

bool AppViewModel::missedScheduledPlaybackPromptVisible() const
{
    return missedScheduledPlaybackTaskCount() > 0;
}

int AppViewModel::missedScheduledPlaybackTaskCount() const
{
    return m_scheduledPlaybackManager.missedTaskCount();
}

QString AppViewModel::missedScheduledPlaybackMessage() const
{
    const auto count = missedScheduledPlaybackTaskCount();
    if (count <= 0) {
        return {};
    }

    auto names = m_scheduledPlaybackManager.missedTaskServerNames();
    const auto totalNameCount = static_cast<int>(names.size());
    const auto remainingNames = std::max(0, totalNameCount - 3);
    names = names.mid(0, std::min(3, totalNameCount));
    const auto chinese = effectiveLanguage(m_languageMode) == QStringLiteral("zh_CN");
    auto sourceText = names.join(chinese ? QStringLiteral("、") : QStringLiteral(", "));
    if (remainingNames > 0) {
        sourceText += chinese
            ? QStringLiteral(" 等 %1 个播放源").arg(remainingNames + names.size())
            : QStringLiteral(" and %1 more").arg(remainingNames);
    }

    if (chinese) {
        return sourceText.isEmpty()
            ? QStringLiteral("发现 %1 个保号策略在应用关闭期间错过运行，是否现在补跑？").arg(count)
            : QStringLiteral("发现 %1 个保号策略在应用关闭期间错过运行（%2），是否现在补跑？")
                  .arg(count)
                  .arg(sourceText);
    }
    return sourceText.isEmpty()
        ? QStringLiteral("%1 keep-alive %2 missed while the app was closed. Run them now?")
              .arg(count)
              .arg(count == 1 ? QStringLiteral("strategy was") : QStringLiteral("strategies were"))
        : QStringLiteral("%1 keep-alive %2 missed while the app was closed (%3). Run them now?")
              .arg(count)
              .arg(count == 1 ? QStringLiteral("strategy was") : QStringLiteral("strategies were"))
              .arg(sourceText);
}

int AppViewModel::scheduledTaskSourceIndex() const
{
    return m_scheduledTaskSourceIndex;
}

void AppViewModel::setScheduledTaskSourceIndex(int value)
{
    if (m_scheduledTaskSourceIndex == value) {
        return;
    }
    m_scheduledTaskSourceIndex = value;
    emit scheduledTaskEditorChanged();
}

int AppViewModel::scheduledTaskDurationMinutes() const
{
    return m_scheduledTaskDurationMinutes;
}

void AppViewModel::setScheduledTaskDurationMinutes(int value)
{
    const auto normalized = std::clamp(value, 5, 720);
    if (m_scheduledTaskDurationMinutes == normalized) {
        return;
    }
    m_scheduledTaskDurationMinutes = normalized;
    emit scheduledTaskEditorChanged();
}

QString AppViewModel::scheduledTaskScheduleType() const
{
    return m_scheduledTaskScheduleType;
}

void AppViewModel::setScheduledTaskScheduleType(const QString& value)
{
    const auto normalized = ScheduledPlaybackSchedule::isSupportedType(value)
        ? value
        : QString::fromLatin1(ScheduledPlaybackSchedule::manualType);
    if (m_scheduledTaskScheduleType == normalized) {
        return;
    }
    m_scheduledTaskScheduleType = normalized;
    emit scheduledTaskEditorChanged();
}

int AppViewModel::scheduledTaskStartHour() const
{
    return m_scheduledTaskStartHour;
}

void AppViewModel::setScheduledTaskStartHour(int value)
{
    const auto normalized = std::clamp(value, 0, 23);
    if (m_scheduledTaskStartHour == normalized) {
        return;
    }
    m_scheduledTaskStartHour = normalized;
    emit scheduledTaskEditorChanged();
}

int AppViewModel::scheduledTaskStartMinute() const
{
    return m_scheduledTaskStartMinute;
}

void AppViewModel::setScheduledTaskStartMinute(int value)
{
    const auto normalized = std::clamp(value, 0, 59);
    if (m_scheduledTaskStartMinute == normalized) {
        return;
    }
    m_scheduledTaskStartMinute = normalized;
    emit scheduledTaskEditorChanged();
}

int AppViewModel::scheduledTaskWeekday() const
{
    return m_scheduledTaskWeekday;
}

void AppViewModel::setScheduledTaskWeekday(int value)
{
    const auto normalized = std::clamp(value, 1, 7);
    if (m_scheduledTaskWeekday == normalized) {
        return;
    }
    m_scheduledTaskWeekday = normalized;
    emit scheduledTaskEditorChanged();
}

int AppViewModel::scheduledTaskMonthDay() const
{
    return m_scheduledTaskMonthDay;
}

void AppViewModel::setScheduledTaskMonthDay(int value)
{
    const auto normalized = std::clamp(value, 1, 31);
    if (m_scheduledTaskMonthDay == normalized) {
        return;
    }
    m_scheduledTaskMonthDay = normalized;
    emit scheduledTaskEditorChanged();
}

QVariantList AppViewModel::scheduledTaskCustomMonthDays() const
{
    QVariantList values;
    values.reserve(m_scheduledTaskCustomMonthDays.size());
    for (const auto day : m_scheduledTaskCustomMonthDays) {
        values.push_back(day);
    }
    return values;
}

bool AppViewModel::scheduledTaskEnabled() const
{
    return m_scheduledTaskEnabled;
}

void AppViewModel::setScheduledTaskEnabled(bool value)
{
    if (m_scheduledTaskEnabled == value) {
        return;
    }
    m_scheduledTaskEnabled = value;
    emit scheduledTaskEditorChanged();
}

void AppViewModel::initialize()
{
    if (auto initResult = m_repository.initialize(); !initResult) {
        setError(initResult.error());
        return;
    }

    m_themeMode = normalizedTheme(m_repository.themeMode());
    m_languageMode = normalizedLanguage(m_repository.languageMode());
    m_historyRetentionDays = m_repository.historyRetentionDays();
    m_lastHistoryPruneDate = QDate::currentDate(); // initialize() already pruned the database.
    m_defaultDownloadDirectory = m_repository.defaultDownloadDirectory();
    m_webDavShowM3u8sIdentifier = m_repository.webDavShowM3u8sIdentifier();
    m_webDavShowM3u8sSourceFileName = m_repository.webDavShowM3u8sSourceFileName();
    m_webDav.setM3u8sVisibility(m_webDavShowM3u8sIdentifier, m_webDavShowM3u8sSourceFileName);
    const auto savedM3u8sOutputDirectory = m_repository.m3u8sOutputDirectory();
    m_m3u8sOutputDirectory = savedM3u8sOutputDirectory.isEmpty()
        ? defaultM3u8sOutputDirectory()
        : QFileInfo(savedM3u8sOutputDirectory).absoluteFilePath();
    // Push the saved FFmpeg override into the shared lookup before the deferred
    // capability probe runs, so the first answer already reflects the choice.
    // Normalized exactly like setM3u8sFfmpegPath: a relative value (hand-edited
    // settings) must not reach locateFfmpegExecutable() and be resolved against
    // whatever the current working directory happens to be.
    const auto savedFfmpegPath = m_repository.m3u8sFfmpegExecutable().trimmed();
    m_m3u8sFfmpegPath = savedFfmpegPath.isEmpty() ? QString()
                                                  : QFileInfo(savedFfmpegPath).absoluteFilePath();
    EncryptedHlsPackager::setConfiguredExecutablePath(m_m3u8sFfmpegPath);
    m_m3u8sOutputMode = m_repository.m3u8sOutputMode() == QStringLiteral("webdav")
        ? QStringLiteral("webdav") : QStringLiteral("local");
    m_m3u8sSegmentDuration = std::clamp(WorkflowSettings::snapshot().value("m3u8s/segmentDuration").toInt(), 2, 30);
    emit m3u8sSegmentDurationChanged();
    m_m3u8sWebDavServiceId = m_repository.m3u8sWebDavServiceId();
    m_m3u8sWebDavPath = m_repository.m3u8sWebDavPath();
    const auto savedFallbackDirectory = m_repository.m3u8sFallbackDirectory();
    m_m3u8sFallbackDirectory = savedFallbackDirectory.isEmpty()
        ? defaultM3u8sOutputDirectory()
        : QFileInfo(savedFallbackDirectory).absoluteFilePath();
    const auto savedM3u8sTemporaryDirectory = m_repository.m3u8sTemporaryDirectory();
    m_m3u8sTemporaryDirectory = savedM3u8sTemporaryDirectory.isEmpty()
        ? QString() : QFileInfo(savedM3u8sTemporaryDirectory).absoluteFilePath();
    m_m3u8sKeepSuccessfulLocal = m_repository.m3u8sKeepSuccessfulLocal();
    m_m3u8sVideoEncoding = normalizedM3u8sVideoEncoding(m_repository.m3u8sVideoEncoding());
    m_m3u8sAutoVideoCodecs = normalizedM3u8sAutoVideoCodecs(m_repository.m3u8sAutoVideoCodecs());
    m_m3u8sAutoVideoTarget = normalizedM3u8sAutoVideoTarget(m_repository.m3u8sAutoVideoTarget());
    m_m3u8sAudioEncoding = normalizedM3u8sAudioEncoding(m_repository.m3u8sAudioEncoding());
    m_m3u8sVideoQuality = normalizedM3u8sVideoQuality(m_repository.m3u8sVideoQuality());
    m_m3u8sContainerFormat = normalizedM3u8sContainerFormat(m_repository.m3u8sContainerFormat());
    m_iptvStreamPreference = m_repository.iptvStreamPreference();
    emit iptvStreamPreferenceChanged();
    m_m3u8sParallelJobs = std::clamp(m_repository.m3u8sParallelJobs(),
                                     1,
                                     EncryptedHlsBatchPackager::maximumParallelJobs());
    m_tsslBackupTarget = m_repository.tsslBackupTarget();
    m_tsslBackupFormat = WorkflowSettings::snapshot().value(QStringLiteral("tsslBackup/format"))
        == QStringLiteral("files") ? QStringLiteral("files") : QStringLiteral("zip");
    if (m_tsslBackupTarget != QStringLiteral("local")
        && m_tsslBackupTarget != QStringLiteral("webdav")
        && m_tsslBackupTarget != QStringLiteral("s3")) {
        m_tsslBackupTarget = QStringLiteral("none");
    }
    const auto savedTsslBackupLocalPath = m_repository.tsslBackupLocalPath();
    m_tsslBackupLocalPath = savedTsslBackupLocalPath.trimmed().isEmpty()
        ? QString() : QFileInfo(savedTsslBackupLocalPath).absoluteFilePath();
    m_tsslBackupWebDavServiceId = m_repository.tsslBackupWebDavServiceId();
    m_tsslBackupWebDavPath = m_repository.tsslBackupWebDavPath();
    m_tsslBackupS3Endpoint = m_repository.tsslBackupS3Endpoint();
    m_tsslBackupS3Bucket = m_repository.tsslBackupS3Bucket();
    m_tsslBackupS3Region = m_repository.tsslBackupS3Region();
    m_tsslBackupS3Prefix = m_repository.tsslBackupS3Prefix();
    m_tsslBackupS3AccessKey = m_repository.tsslBackupS3AccessKey();
    if (const auto secret = CredentialStore::loadSecret(QStringLiteral("tsslBackupS3Secret")); secret && *secret) {
        m_tsslBackupS3SecretConfigured = !(*secret)->isEmpty();
    }
    emit themeModeChanged();
    emit effectiveThemeChanged();
    emit languageModeChanged();
    emit historyRetentionChanged();
    emit defaultDownloadDirectoryChanged();
    emit webDavDisplaySettingsChanged();
    emit m3u8sParallelJobsChanged();
    emit m3u8sSettingsChanged();
    emit tsslBackupChanged();
    emit privacyPinChanged();
    emit translationsChanged();
    refreshServiceCards();
    refreshLocalMediaRoots();
    refreshLinkPlaybackHistory();
    refreshTsslPackages();
    refreshGlobalHistory();
    refreshPrivacyCards();
    refreshUsageStats();
    refreshScheduledEmbySources();
    refreshScheduledPlaybackTasks();
    setCurrentView(QStringLiteral("services"));
    // Probe the external FFmpeg once per start (方案 B). Deferred slightly so
    // the child processes never compete with first-paint and the warning
    // cannot flash before the window settles.
    QTimer::singleShot(800, this, [this]() { startFfmpegCapabilityProbe(); });
    if (automaticUpdateCheck()) {
        const auto lastChecked = m_repository.updateLastCheckedAt();
        if (!lastChecked.isValid() || lastChecked.toLocalTime().date() != QDate::currentDate()) {
            QTimer::singleShot(1500, this, [this]() { checkForUpdates(); });
        } else {
            m_updateStatus = QStringLiteral("Already checked today");
            emit updateStateChanged();
        }
    }
}

void AppViewModel::beginAddServiceCard()
{
    ++m_serviceEditorRevision;
    m_pendingHistoryReplay.reset();
    setPendingServiceCard(std::nullopt);
    setServerName(QString {});
    setServerUrl(QString {});
    setUsername(QString {});
    setPassword(QString {});
    setIptvFilePath(QString {});
    setServiceType(QStringLiteral("Emby"));
    setAutoLogin(true);
    setTrustSelfSignedCertificate(false);
}

void AppViewModel::login()
{
    clearError();
    const auto server = makeServerConfig();

    if (server.baseUrl.isEmpty() || m_username.trimmed().isEmpty()) {
        setError(QStringLiteral("Server URL and username are required"));
        return;
    }

    startLogin(server, m_password);
}

void AppViewModel::saveServiceCard()
{
    if (m_iptvImportRunning) return;
    if (m_serviceActivationInFlight) invalidateServiceActivation(true);
    clearError();
    const auto server = makeServerConfig();
    if (m_pendingServiceCard) m_serviceCredentials.forget(m_pendingServiceCard->server.id);
    m_serviceCredentials.forget(server.id);
    if (server.serviceType == ServiceType::Navidrome) {
        openNavidrome(server, m_password, true);
        return;
    }
    if (server.serviceType == ServiceType::IPTV) {
        if (m_iptvFilePath.trimmed().isEmpty()) {
            setError(QStringLiteral("Select an M3U or M3U8 playlist file"));
            return;
        }

        using Result = std::expected<void, QString>;
        const auto source = m_iptvFilePath;
        const auto previousId = m_pendingServiceCard ? m_pendingServiceCard->server.id : QString{};
        const auto revision = m_serviceEditorRevision;
        const auto originatingView = m_currentView;
        auto* watcher = new QFutureWatcher<Result>(this);
        m_iptvImportRunning = true;
        emit loadingChanged();
        connect(watcher, &QFutureWatcherBase::finished, this,
                [this, watcher, revision, originatingView] {
            auto result = watcher->future().takeResult();
            watcher->deleteLater();
            m_iptvImportRunning = false;
            emit loadingChanged();
            refreshServiceCards();
            if (revision != m_serviceEditorRevision || originatingView != m_currentView) {
                if (!result) AppLogger::warning(QStringLiteral("iptv"), result.error());
                return;
            }
            if (!result) { setError(result.error()); return; }
            AppLogger::info(QStringLiteral("iptv"),
                            QStringLiteral("Imported IPTV playlist into managed application storage"));
            setPendingServiceCard(std::nullopt);
            setIptvFilePath(QString{});
            setCurrentView(QStringLiteral("services"));
        });
        // Parsing, copying and SQL writes use only captured values and a
        // connection created/destroyed on this worker; no GUI repository crosses threads.
        watcher->setFuture(QtConcurrent::run([path = m_databasePathOverride, server, source, previousId]() -> Result {
            SessionRepository repository(QStringLiteral("iptv_import_%1").arg(
                QUuid::createUuid().toString(QUuid::WithoutBraces)), path);
            if (auto initialized = repository.initialize(); !initialized) return initialized;
            const auto storageRoot = path.isEmpty() ? QString{} : QFileInfo(path).absolutePath();
            if (auto saved = ServiceOperations::savePlaylist(repository, server, source, storageRoot); !saved) return saved;
            if (!previousId.isEmpty() && previousId != server.id) return repository.deleteServer(previousId, false);
            return {};
        }));
        return;
    }

    if (server.serviceType == ServiceType::WebDAV) {
        if (server.baseUrl.isEmpty() || server.username.isEmpty()) {
            setError(QStringLiteral("WebDAV endpoint and username are required"));
            return;
        }

        if (m_pendingServiceCard && m_pendingServiceCard->server.id != server.id) {
            CredentialStore::deletePassword(m_pendingServiceCard->server.id);
            m_repository.deleteServer(m_pendingServiceCard->server.id, false);
        }

        if (!m_password.isEmpty()) {
            saveWebDavCredentials(server, m_password);
        }

        if (auto saveResult = ServiceOperations::save(m_repository, server); !saveResult) {
            setError(saveResult.error());
            return;
        }
        setPendingServiceCard(std::nullopt);
        setPassword(QString {});
        refreshServiceCards();
        setCurrentView(QStringLiteral("services"));
        return;
    }

    if (server.baseUrl.isEmpty() || server.username.isEmpty()) {
        setError(QStringLiteral("Server URL and username are required"));
        return;
    }

    if (!m_password.isEmpty()) {
        if (m_pendingServiceCard && m_pendingServiceCard->server.id != server.id) {
            m_repository.deleteServer(m_pendingServiceCard->server.id, false);
        }
        startLogin(server, m_password);
        return;
    }

    if (m_pendingServiceCard && m_pendingServiceCard->server.id != server.id) {
        m_repository.deleteServer(m_pendingServiceCard->server.id, false);
    }
    if (auto saveResult = ServiceOperations::save(m_repository, server); !saveResult) {
        setError(saveResult.error());
        return;
    }
    setPendingServiceCard(std::nullopt);
    refreshServiceCards();
    setCurrentView(QStringLiteral("services"));
}

void AppViewModel::invalidateServiceActivation(bool keepPendingCard)
{
    ++m_serviceActivationGeneration;
    m_serviceActivationInFlight = false;
    m_serviceCardTransitionActive = false;
    m_serviceCardTransitionExpanded = true;
    m_pendingServiceActivationCommit = {};
    if (!keepPendingCard) setPendingServiceCard(std::nullopt);
    if (m_currentView == QStringLiteral("services")) {
        setLoading(false);
    }
}

void AppViewModel::selectServiceCard(int row)
{
    if (m_loading) {
        return;
    }

    clearError();
    m_pendingHistoryReplay.reset();
    const auto card = m_services.cardAt(row);
    if (!card) {
        return;
    }

    // Warm the same Qt network manager that will serve the first request while
    // the card is expanding.  This overlaps DNS/TCP/TLS setup with the visual
    // transition without doing any model work on the GUI thread.  Explicit
    // self-signed TLS stays on the normal request path so its per-reply
    // certificate policy remains authoritative.
    const QUrl serviceUrl(card->server.baseUrl);
    switch (card->server.serviceType) {
    case ServiceType::Emby:
        m_embyNetworkClient.preconnect(serviceUrl, card->server.trustSelfSignedCertificate);
        break;
    case ServiceType::Jellyfin:
        m_jellyfinNetworkClient.preconnect(serviceUrl, card->server.trustSelfSignedCertificate);
        break;
    case ServiceType::WebDAV:
        m_webDavClient.preconnect(serviceUrl, card->server.trustSelfSignedCertificate);
        break;
    default:
        break;
    }

    const auto activationGeneration = ++m_serviceActivationGeneration;
    m_serviceActivationInFlight = true;
    m_pendingServiceActivationCommit = {};
    m_serviceCardTransitionActive = pageTransitionsEnabled();
    m_serviceCardTransitionExpanded = !m_serviceCardTransitionActive;
    if (m_serviceCardTransitionActive) {
        // A defensive timeout prevents a hidden/early-destroyed QML card from
        // leaving the activation result behind the transition gate forever.
        QTimer::singleShot(serviceTransitionFallbackMs, this,
                           [this, activationGeneration]() {
            if (activationGeneration == m_serviceActivationGeneration
                && m_serviceCardTransitionActive
                && !m_serviceCardTransitionExpanded) {
                serviceCardTransitionExpanded();
            }
        });
    }

    setPendingServiceCard(*card);
    const auto selectedServerId = card->server.id;
    setLoading(true);
    QTimer::singleShot(serviceActivationFeedbackMs, this,
                       [this, card = *card, selectedServerId, activationGeneration]() {
        if (activationGeneration != m_serviceActivationGeneration
            || m_currentView != QStringLiteral("services") || !m_pendingServiceCard
            || m_pendingServiceCard->server.id != selectedServerId) {
            if (activationGeneration == m_serviceActivationGeneration
                && m_serviceActivationInFlight) {
                invalidateServiceActivation();
            }
            return;
        }

        auto* watcher = new QFutureWatcher<ServiceActivationResult>(this);
        connect(watcher, &QFutureWatcherBase::finished,
                this,
                [this, watcher, card, selectedServerId, activationGeneration]() mutable {
            auto result = watcher->future().takeResult();
            watcher->deleteLater();
            if (activationGeneration != m_serviceActivationGeneration
                || m_currentView != QStringLiteral("services") || !m_pendingServiceCard
                || m_pendingServiceCard->server.id != selectedServerId) {
                if (activationGeneration == m_serviceActivationGeneration
                    && m_serviceActivationInFlight) {
                    invalidateServiceActivation();
                }
                return;
            }

            // Keep the move-only activation payload alive while it waits for
            // the QML geometry transition.  No model, session, or page state
            // is touched until the gate opens.
            auto sharedResult = std::make_shared<ServiceActivationResult>(std::move(result));
            auto commit = [this,
                           card,
                           selectedServerId,
                           activationGeneration,
                           sharedResult]() mutable {
                if (activationGeneration != m_serviceActivationGeneration
                    || m_currentView != QStringLiteral("services") || !m_pendingServiceCard
                    || m_pendingServiceCard->server.id != selectedServerId) {
                    if (activationGeneration == m_serviceActivationGeneration
                        && m_serviceActivationInFlight) {
                        invalidateServiceActivation();
                    }
                    return;
                }

                m_serviceActivationInFlight = false;
                m_serviceCardTransitionActive = false;
                m_serviceCardTransitionExpanded = true;
                auto& result = *sharedResult;
                if (!result) {
                    setLoading(false);
                    setError(result.error());
                    return;
                }

                setServerUrl(card.server.baseUrl);
                setServerName(card.server.name);
                setUsername(card.server.username);
                setServiceType(serviceTypeToString(card.server.serviceType));
                setTrustSelfSignedCertificate(card.server.trustSelfSignedCertificate);
                setAutoLogin(card.server.autoLogin);
                setIptvFilePath(card.server.serviceType == ServiceType::IPTV
                                    ? card.server.baseUrl
                                    : QString {});

                if (card.server.serviceType == ServiceType::IPTV) {
                    if (!result->iptvPlaylist) {
                        setLoading(false);
                        setError(QStringLiteral("IPTV playlist data was not found"));
                        return;
                    }
                    applyIptvService(card,
                                     std::move(*result->iptvPlaylist),
                                     std::move(result->iptvChannels));
                    setLoading(false);
                    return;
                }
                if (card.server.serviceType == ServiceType::WebDAV || card.server.serviceType == ServiceType::Navidrome) {
                    if (!result->warning.isEmpty()) {
                        setError(result->warning);
                    }
                    if (card.server.autoLogin && result->storedPassword) {
                        if (card.server.serviceType == ServiceType::Navidrome) {
                            openNavidrome(card.server, *result->storedPassword, false, true);
                        } else {
                            m_serviceCredentials.remember(card.server, *result->storedPassword);
                            loadWebDavService(card, *result->storedPassword);
                        }
                        return;
                    }
                    setLoading(false);
                    emit passwordRequired(card.server.name, card.server.username);
                    return;
                }
                if (!card.server.autoLogin || !result->session) {
                    setLoading(false);
                    emit passwordRequired(card.server.name, card.server.username);
                    return;
                }

                if (!result->sessionReference.isEmpty()) {
                    m_serviceCredentials.remember(result->session->server, result->session->accessToken,
                                                  result->sessionReference);
                }
                setSession(std::move(*result->session));
                loadServiceHome();
                // Keep the selected card in its loading state until the
                // initial home requests have produced valid data.  Clearing it
                // here made the card stop animating while the page was still
                // being prepared.
            };

            if (m_serviceCardTransitionActive && !m_serviceCardTransitionExpanded
                && pageTransitionsEnabled()) {
                m_pendingServiceActivationCommit = std::move(commit);
            } else {
                // Queue even the already-expanded path so the final frame of
                // the geometry animation can be presented before heavy model
                // work starts.
                QTimer::singleShot(serviceActivationCommitDelayMs, this, std::move(commit));
            }
        });
        watcher->setFuture(QtConcurrent::run([card, path = m_databasePathOverride,
                                              cached = m_serviceCredentials.lookup(card.server)]() {
            return prepareServiceActivation(card, path, cached);
        }));
    });
}

void AppViewModel::serviceCardTransitionExpanded()
{
    if (!m_serviceCardTransitionActive) {
        return;
    }

    m_serviceCardTransitionExpanded = true;
    if (!m_pendingServiceActivationCommit) {
        return;
    }

    auto commit = std::move(m_pendingServiceActivationCommit);
    m_pendingServiceActivationCommit = {};
    QTimer::singleShot(serviceActivationCommitDelayMs, this, std::move(commit));
}

void AppViewModel::serviceCardTransitionAborted()
{
    // A close/error can interrupt the opening geometry before the QML
    // expansion callback is delivered.  Drop the worker result in that case
    // instead of allowing the fallback timer to commit it behind a card that
    // is already shrinking.
    if (m_serviceActivationInFlight || m_serviceCardTransitionActive
        || m_pendingServiceActivationCommit) {
        invalidateServiceActivation();
    }
}

void AppViewModel::serviceCardTransitionCanceled()
{
    if (!m_serviceCardTransitionActive) {
        return;
    }

    m_serviceCardTransitionExpanded = true;
    if (!m_pendingServiceActivationCommit) {
        return;
    }

    auto commit = std::move(m_pendingServiceActivationCommit);
    m_pendingServiceActivationCommit = {};
    QTimer::singleShot(serviceActivationCommitDelayMs, this, std::move(commit));
}

void AppViewModel::editServiceCard(int row)
{
    ++m_serviceEditorRevision;
    const auto card = m_services.cardAt(row);
    if (!card) {
        return;
    }

    setPendingServiceCard(*card);
    setServerUrl(card->server.baseUrl);
    setServerName(card->server.name);
    setUsername(card->server.username);
    setServiceType(serviceTypeToString(card->server.serviceType));
    setTrustSelfSignedCertificate(card->server.trustSelfSignedCertificate);
    setAutoLogin(card->server.autoLogin);
    setIptvFilePath(card->server.serviceType == ServiceType::IPTV ? card->server.baseUrl : QString {});
}

void AppViewModel::loginSelectedService(const QString& password)
{
    clearError();
    if (!m_pendingServiceCard) {
        setError(QStringLiteral("No service is selected"));
        return;
    }
    m_serviceCredentials.forget(m_pendingServiceCard->server.id);
    if (m_pendingServiceCard->server.serviceType == ServiceType::IPTV) {
        loadIptvService(*m_pendingServiceCard);
        return;
    }
    if (m_pendingServiceCard->server.serviceType == ServiceType::WebDAV) {
        if (m_pendingServiceCard->server.autoLogin && !password.isEmpty()) {
            saveWebDavCredentials(m_pendingServiceCard->server, password);
        }
        if (m_pendingHistoryReplay &&
            m_pendingHistoryReplay->source == PlaybackHistorySource::WebDav &&
            m_pendingHistoryReplay->serviceId == m_pendingServiceCard->server.id) {
            const auto historyItem = *m_pendingHistoryReplay;
            const auto card = *m_pendingServiceCard;
            m_pendingHistoryReplay.reset();
            startWebDavHistoryPlayback(card, password, historyItem);
            return;
        }
        loadWebDavService(*m_pendingServiceCard, password);
        return;
    }

    startLogin(m_pendingServiceCard->server, password);
}

void AppViewModel::attachFileDialogWindow(QObject* window)
{
    m_fileDialogs.attachWindow(qobject_cast<QWindow*>(window));
}

void AppViewModel::chooseIptvPlaylistFile()
{
    m_fileDialogs.openFile(trText(QStringLiteral("iptv.selectFile")), m_iptvFilePath,
                          QStringLiteral("IPTV playlists (*.m3u *.m3u8);;All files (*)"),
                          [this](const QString& selected) {
        if (selected.isEmpty()) return;
        setIptvFilePath(selected);
        if (m_serverName.trimmed().isEmpty()) {
            const QFileInfo fileInfo(selected);
            setServerName(fileInfo.completeBaseName());
        }
    });
}

void AppViewModel::selectIptvGroup(const QString& groupName)
{
    const auto normalized = groupName.isEmpty() ? allIptvGroup() : groupName;
    if (m_iptvSelectedGroup == normalized) {
        return;
    }
    m_iptvSelectedGroup = normalized;
    emit iptvSelectedGroupChanged();
    applyIptvFilters();
}

void AppViewModel::openLocalMedia()
{
    clearError();
    clearCurrentPlayback();
    m_selectedItem.reset();
    clearSeriesDetails();
    syncSelectedPeople();
    clearLocalMediaDirectory();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("local"));
    // Let the page transition render before loading the local roots from
    // SQLite.  The read itself is performed on a worker in
    // refreshLocalMediaRoots().
    QTimer::singleShot(0, this, [this]() {
        if (m_currentView == QStringLiteral("local")) {
            refreshLocalMediaRoots();
        }
    });
}

void AppViewModel::addLocalMediaRoot(const QUrl& folderUrl)
{
    clearError();
    if (!folderUrl.isLocalFile()) {
        setError(trText(QStringLiteral("local.folderUnavailable")));
        return;
    }

    const auto requestGeneration = ++m_localMediaRequestGeneration;
    if (!m_localMediaLoading) {
        m_localMediaLoading = true;
        emit localMediaLoadingChanged();
    }
    const auto selectedPath = folderUrl.toLocalFile();
    m_localMediaService.browseDirectoryWithinRootAsync(
        selectedPath,
        selectedPath,
        [this, requestGeneration](LocalMediaService::DirectoryListingResult result) mutable {
            if (requestGeneration != m_localMediaRequestGeneration) {
                return;
            }
            if (!result) {
                m_localMediaLoading = false;
                emit localMediaLoadingChanged();
                setError(trText(QStringLiteral("local.folderUnavailable")));
                AppLogger::warning(QStringLiteral("local-media"), result.error());
                return;
            }

            const auto id = localMediaRootIdFor(result->path);
            LocalMediaRoot root;
            int rootRow = -1;
            for (int row = 0; row < m_localMediaRoots.count(); ++row) {
                const auto existing = m_localMediaRoots.rootAt(row);
                if (existing && existing->id == id) {
                    root = *existing;
                    root.available = true;
                    rootRow = row;
                    m_localMediaRoots.setRootAvailable(row, true);
                    break;
                }
            }

            if (rootRow < 0) {
                auto displayName = QFileInfo(result->path).fileName();
                if (displayName.isEmpty()) {
                    displayName = QDir(result->path).dirName();
                }
                if (displayName.isEmpty()) {
                    displayName = QDir::toNativeSeparators(result->path);
                }
                root = LocalMediaRoot {
                    .id = id,
                    .name = displayName,
                    .path = result->path,
                    .sortOrder = m_localMediaRoots.count(),
                    .available = true,
                };
                if (auto saved = m_repository.saveLocalMediaRoot(root); !saved) {
                    m_localMediaLoading = false;
                    emit localMediaLoadingChanged();
                    setError(saved.error());
                    return;
                }
                m_localMediaRoots.appendRoot(root);
                AppLogger::info(QStringLiteral("local-media"),
                                QStringLiteral("Added a local media folder"));
            }

            m_currentLocalMediaRoot = std::move(root);
            m_localMediaCurrentPath = std::move(result->path);
            m_localMediaItems.setItems(std::move(result->items));
            m_localMediaLoading = false;
            emit localMediaLoadingChanged();
            emit localMediaDirectoryChanged();
            AppLogger::info(QStringLiteral("local-media"),
                            QStringLiteral("Loaded %1 local directory entries")
                                .arg(m_localMediaItems.count()));
        });
}

void AppViewModel::openLocalMediaRoot(int row)
{
    clearError();
    const auto root = m_localMediaRoots.rootAt(row);
    if (!root) {
        return;
    }
    if (!root->available) {
        setError(trText(QStringLiteral("local.folderUnavailable")));
        return;
    }
    m_currentLocalMediaRoot = *root;
    emit localMediaDirectoryChanged();
    loadLocalMediaDirectory(root->path);
}

void AppViewModel::deleteLocalMediaRoot(int row)
{
    clearError();
    const auto root = m_localMediaRoots.rootAt(row);
    if (!root) {
        return;
    }
    if (auto result = m_repository.deleteLocalMediaRoot(root->id); !result) {
        setError(result.error());
        return;
    }
    if (m_currentLocalMediaRoot && m_currentLocalMediaRoot->id == root->id) {
        clearLocalMediaDirectory();
    }
    refreshLocalMediaRoots();
    AppLogger::info(QStringLiteral("local-media"), QStringLiteral("Removed a local media folder configuration"));
}

void AppViewModel::openLocalMediaItem(int row)
{
    clearError();
    const auto item = m_localMediaItems.itemAt(row);
    if (!item) {
        return;
    }
    if (!localMediaPathIsInsideRoot(item->path)) {
        setError(trText(QStringLiteral("local.folderUnavailable")));
        return;
    }
    if (item->directory) {
        loadLocalMediaDirectory(item->path);
        return;
    }
    if (!QFileInfo::exists(item->path) || !LocalMediaService::isSupportedVideoFile(item->path)) {
        setError(trText(QStringLiteral("local.fileUnavailable")));
        return;
    }

    startLocalVideoPlayback(item->path, item->name, true);
    AppLogger::info(QStringLiteral("local-media"), QStringLiteral("Opening local video playback"));
}

bool AppViewModel::openDroppedLocalVideo(const QUrl& url, double replacedPositionSeconds)
{
    clearError();
    const auto resolved = LocalMediaService::resolveVideoFile(url);
    if (!resolved) {
        setError(trText(QStringLiteral("local.dropUnsupported")));
        AppLogger::warning(QStringLiteral("local-media"), QStringLiteral("Rejected a dropped local video URL"));
        return false;
    }

    const auto stopPosition = m_currentPlaybackUrl.isEmpty()
        ? -1.0
        : std::max(0.0, replacedPositionSeconds);
    startLocalVideoPlayback(*resolved, QFileInfo(*resolved).fileName(), false, stopPosition);
    AppLogger::info(QStringLiteral("local-media"), QStringLiteral("Opening dropped local video playback"));
    return true;
}

void AppViewModel::startLocalVideoPlayback(const QString& path,
                                           const QString& displayName,
                                           bool retainLocalDirectory,
                                           double replacedPositionSeconds,
                                           double startPositionSeconds)
{
    invalidateMediaServerPlaybackRequest();
    if (LocalMediaService::isEncryptedHlsManifest(path)) {
        const auto generation = ++m_encryptedHlsPrepareGeneration;
        m_encryptedHlsPreparing = true;
        setLoading(true);
        m_encryptedHlsPlaybackProxy.prepareLocalStream(
            path,
            [this,
             generation,
             path,
             displayName,
             retainLocalDirectory,
             replacedPositionSeconds,
             startPositionSeconds](EncryptedHlsPrepareResult result) {
                if (generation != m_encryptedHlsPrepareGeneration) {
                    if (result) {
                        m_encryptedHlsPlaybackProxy.revoke(result->sessionId);
                    }
                    return;
                }
                m_encryptedHlsPreparing = false;
                setLoading(false);
                if (!result) {
                    setError(result.error());
                    return;
                }
                finishLocalVideoPlayback(path,
                                         result->url,
                                         result->displayName.isEmpty() ? displayName : result->displayName,
                                         retainLocalDirectory,
                                         replacedPositionSeconds,
                                         startPositionSeconds,
                                         result->sessionId);
            });
        return;
    }
    finishLocalVideoPlayback(path,
                             QUrl::fromLocalFile(path),
                             displayName,
                             retainLocalDirectory,
                             replacedPositionSeconds,
                             startPositionSeconds);
}

void AppViewModel::finishLocalVideoPlayback(const QString& path,
                                            const QUrl& playbackUrl,
                                            const QString& displayName,
                                            bool retainLocalDirectory,
                                            double replacedPositionSeconds,
                                            double startPositionSeconds,
                                            const QString& encryptedSessionId)
{
    clearCurrentPlayback(replacedPositionSeconds);
    if (!retainLocalDirectory) {
        clearLocalMediaDirectory();
    }

    setForegroundPlaybackActive(true);
    m_playbackOrigin = PlaybackOrigin::Local;
    m_currentPlaybackUrl = playbackUrl;
    m_currentLocalPlaybackPath = path;
    m_encryptedHlsPlaybackSessionId = encryptedSessionId;
    m_currentIptvChannelId.clear();
    m_currentMediaSourceId.clear();
    m_currentPlaySessionId.clear();
    m_playbackHttpUsername.clear();
    m_playbackHttpPassword.clear();
    m_playbackAllowInsecureTls = false;
    m_currentPlaybackStartSeconds = std::max(0.0, startPositionSeconds);
    m_lastPlaybackReportSeconds = -1.0;
    m_playbackStartedReported = false;

    MediaItem media;
    media.id = path;
    media.name = displayName;
    media.itemType = QStringLiteral("Local Video");
    m_selectedItem = std::move(media);
    clearSeriesDetails();
    syncSelectedPeople();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("player"));
}

void AppViewModel::localMediaBack()
{
    if (!m_currentLocalMediaRoot || m_localMediaCurrentPath.isEmpty()) {
        backToServices();
        return;
    }

    auto current = QDir::fromNativeSeparators(QDir::cleanPath(m_localMediaCurrentPath));
    const auto root = QDir::fromNativeSeparators(QDir::cleanPath(m_currentLocalMediaRoot->path));
#ifdef Q_OS_WIN
    const auto atRoot = current.compare(root, Qt::CaseInsensitive) == 0;
#else
    const auto atRoot = current == root;
#endif
    if (atRoot) {
        clearLocalMediaDirectory();
        return;
    }

    QDir parent(current);
    if (!parent.cdUp() || !localMediaPathIsInsideRoot(parent.absolutePath())) {
        clearLocalMediaDirectory();
        return;
    }
    loadLocalMediaDirectory(parent.absolutePath());
}

void AppViewModel::refreshLocalMediaDirectory()
{
    if (m_currentLocalMediaRoot && !m_localMediaCurrentPath.isEmpty()) {
        loadLocalMediaDirectory(m_localMediaCurrentPath);
    } else {
        refreshLocalMediaRoots();
    }
}

void AppViewModel::openLinkPlayback()
{
    clearError();
    clearCurrentPlayback();
    m_selectedItem.reset();
    clearSeriesDetails();
    syncSelectedPeople();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("link"));
    QTimer::singleShot(0, this, [this]() {
        if (m_currentView == QStringLiteral("link")) {
            refreshLinkPlaybackHistory();
        }
    });
}

bool AppViewModel::playLink()
{
    clearError();
    const auto playbackUrl = LinkPlaybackService::resolvePlaybackUrl(m_linkPlaybackAddress);
    if (!playbackUrl) {
        setError(trText(linkPlaybackErrorKey(playbackUrl.error())));
        AppLogger::warning(QStringLiteral("link-playback"), QStringLiteral("Rejected an invalid playback link"));
        return false;
    }

    return startLinkPlayback(*playbackUrl);
}

bool AppViewModel::playLinkHistory(const QString& recordId)
{
    clearError();
    const auto* historyItem = m_linkPlaybackHistory.itemById(recordId);
    if (!historyItem) {
        refreshLinkPlaybackHistory();
        setError(trText(QStringLiteral("link.historyInvalid")));
        return false;
    }

    const auto playbackUrl = LinkPlaybackService::resolvePlaybackUrl(
        historyItem->playbackUrl.toString(QUrl::FullyEncoded));
    if (!playbackUrl) {
        setError(trText(QStringLiteral("link.historyInvalid")));
        AppLogger::warning(QStringLiteral("link-playback"), QStringLiteral("Rejected an invalid saved playback link"));
        return false;
    }

    setLinkPlaybackAddress(playbackUrl->toString(QUrl::FullyEncoded));
    return startLinkPlayback(*playbackUrl);
}

void AppViewModel::deleteLinkPlaybackHistory(const QString& recordId)
{
    clearError();
    if (auto result = m_repository.deletePlaybackHistory(recordId); !result) {
        AppLogger::warning(QStringLiteral("link-playback"),
                           QStringLiteral("Delete playback history failed: %1").arg(result.error()));
        setError(trText(QStringLiteral("link.historyDeleteFailed")));
        return;
    }
    refreshLinkPlaybackHistory();
    refreshGlobalHistory();
    AppLogger::info(QStringLiteral("link-playback"), QStringLiteral("Deleted one playback history record"));
}

bool AppViewModel::startLinkPlayback(const QUrl& playbackUrl, double startPositionSeconds)
{
    clearCurrentPlayback();
    setForegroundPlaybackActive(true);
    m_playbackOrigin = PlaybackOrigin::Link;
    m_currentPlaybackUrl = playbackUrl;
    m_currentIptvChannelId.clear();
    m_currentMediaSourceId.clear();
    m_currentPlaySessionId.clear();
    m_playbackHttpUsername.clear();
    m_playbackHttpPassword.clear();
    m_playbackAllowInsecureTls = false;
    m_currentPlaybackStartSeconds = std::max(0.0, startPositionSeconds);
    m_lastPlaybackReportSeconds = -1.0;
    m_playbackStartedReported = false;

    MediaItem item;
    item.id = QStringLiteral("link-playback");
    item.name = LinkPlaybackService::displayName(playbackUrl);
    item.itemType = trText(QStringLiteral("link.mediaType"));
    m_selectedItem = std::move(item);
    clearSeriesDetails();
    syncSelectedPeople();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("player"));
    AppLogger::info(QStringLiteral("link-playback"), QStringLiteral("Opening HTTP media playback"));
    return true;
}

void AppViewModel::recordLinkPlaybackHistory(const QString& recordId,
                                             const QUrl& playbackUrl,
                                             const QDateTime& playedAt)
{
    const LinkPlaybackHistoryItem item {
        .id = recordId,
        .playbackUrl = playbackUrl,
        .playedDate = playedAt.toLocalTime().date(),
        .playedAt = playedAt.toUTC(),
        .privacyMode = m_privacyMode,
    };
    if (auto result = m_repository.saveLinkPlaybackHistory(item); !result) {
        AppLogger::warning(QStringLiteral("link-playback"),
                           QStringLiteral("Save playback history failed: %1").arg(result.error()));
        return;
    }
    refreshLinkPlaybackHistory();
}

void AppViewModel::refreshLinkPlaybackHistory()
{
    const auto generation = ++m_linkPlaybackHistoryRequestGeneration;
    const auto privacyMode = m_privacyMode;
    auto* watcher = new QFutureWatcher<std::expected<std::vector<LinkPlaybackHistoryItem>, QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation, privacyMode]() mutable {
        auto result = watcher->future().takeResult();
        watcher->deleteLater();
        if (generation != m_linkPlaybackHistoryRequestGeneration
            || privacyMode != m_privacyMode) {
            return;
        }
        if (!result) {
            AppLogger::warning(QStringLiteral("link-playback"),
                               QStringLiteral("Load playback history failed: %1").arg(result.error()));
            setError(trText(QStringLiteral("link.historyLoadFailed")));
            return;
        }

        std::vector<LinkPlaybackHistoryItem> visibleItems;
        visibleItems.reserve(result->size());
        for (auto item : *result) {
            const auto playbackUrl = LinkPlaybackService::resolvePlaybackUrl(
                item.playbackUrl.toString(QUrl::FullyEncoded));
            if (!playbackUrl || !item.playedDate.isValid() || !item.playedAt.isValid()) {
                AppLogger::warning(QStringLiteral("link-playback"), QStringLiteral("Ignored an invalid playback history record"));
                continue;
            }
            item.playbackUrl = *playbackUrl;
            item.displayName = LinkPlaybackService::displayName(*playbackUrl);
            item.displayAddress = LinkPlaybackService::displayAddress(*playbackUrl);
            visibleItems.push_back(std::move(item));
        }
        m_linkPlaybackHistory.setItems(std::move(visibleItems));
    });
    watcher->setFuture(QtConcurrent::run([privacyMode, path = m_databasePathOverride]() {
        SessionRepository repository(serviceActivationConnectionName(), path);
        return repository.loadLinkPlaybackHistory(privacyMode);
    }));
}

PlaybackHistorySource AppViewModel::selectedGlobalHistorySource() const
{
    return playbackHistorySourceFromString(m_globalHistoryFilter);
}

void AppViewModel::openGlobalHistoryForDay(const QString& date)
{
    const auto day = QDate::fromString(date, Qt::ISODate);
    const auto today = QDate::currentDate();
    if (!day.isValid() || day.toString(Qt::ISODate) != date || day > today || day.daysTo(today) >= m_historyRetentionDays)
        return;
    openGlobalHistory();
    m_globalHistoryFilter = QStringLiteral("All");
    setHistoryFilters(0, -1, date, date);
}

void AppViewModel::openGlobalHistory()
{
    ++m_globalHistoryReplayGeneration;
    m_pendingHistoryReplay.reset();
    clearError();
    clearSeriesDetails();
    clearCurrentPlayback();
    emit playbackChanged();
    // Invalidate a refresh that may still belong to the previous visit before
    // scheduling the new one.  Keeping the old model visible under the opaque
    // card surface is cheaper than clearing and rebuilding it during the
    // opening animation.
    const auto refreshGeneration = ++m_globalHistoryRequestGeneration;
    if (m_globalHistoryLoading) {
        m_globalHistoryLoading = false;
        emit globalHistoryStateChanged();
    }
    setCurrentView(QStringLiteral("globalHistory"));
    const auto refreshDelay = pageTransitionsEnabled() ? builtInServiceRefreshDelayMs : 0;
    QTimer::singleShot(refreshDelay, this, [this, refreshGeneration]() {
        if (m_currentView == QStringLiteral("globalHistory")
            && !m_historyBatchBusy && !m_historyBatchPreview.count() && !m_globalPlaybackHistory.selectedCount()
            && refreshGeneration == m_globalHistoryRequestGeneration) {
            loadGlobalHistoryPage(HistoryLoad::Replace);
        }
    });
}

void AppViewModel::refreshGlobalHistory()
{
    loadGlobalHistoryPage(HistoryLoad::Reset);
}

void AppViewModel::loadMoreGlobalHistory()
{
    if (!m_globalHistoryLoading && m_globalHistoryHasMore) {
        loadGlobalHistoryPage(HistoryLoad::Append);
    }
}

void AppViewModel::loadGlobalHistoryPage(HistoryLoad mode)
{
    // Keep the loaded window on deletion so surviving cards retain their delegates.
    const bool afterDelete = mode == HistoryLoad::AfterDelete;
    const int pageSize = afterDelete ? std::max(m_globalHistoryNextStartIndex, m_globalHistoryPageSize) : m_globalHistoryPageSize;
    const bool resetItems = mode != HistoryLoad::Append;
    const auto generation = ++m_globalHistoryRequestGeneration;
    m_globalHistoryLoading = true;
    if (resetItems) {
        cancelHistoryBatch();
        m_globalPlaybackHistory.selectLoaded(false);
        m_globalHistoryHasMore = false;
        m_globalHistoryNextStartIndex = 0;
    }
    if (mode == HistoryLoad::Reset) {
        m_globalHistorySummary.clear();
        m_globalPlaybackHistory.clear();
    }
    emit globalHistoryStateChanged();

    const auto privacyMode = m_privacyMode;
    const auto startIndex = m_globalHistoryNextStartIndex;
    const auto source = selectedGlobalHistorySource();
    auto* watcher = new QFutureWatcher<GlobalHistoryPageResult>(this);
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, watcher, generation, resetItems, privacyMode, afterDelete, pageSize]() mutable {
                auto result = watcher->future().takeResult();
                watcher->deleteLater();
                if (generation != m_globalHistoryRequestGeneration) {
                    return;
                }
                if (privacyMode != m_privacyMode) {
                    m_globalHistoryLoading = false;
                    emit globalHistoryStateChanged();
                    return;
                }
                if (!result) {
                    if (resetItems) {
                        m_globalHistorySummary.clear();
                        m_globalPlaybackHistory.clear();
                    }
                    m_globalHistoryLoading = false;
                    m_globalHistoryHasMore = false;
                    emit globalHistoryStateChanged();
                    AppLogger::warning(QStringLiteral("global-history"),
                                       QStringLiteral("Load playback history failed: %1").arg(result.error()));
                    setError(trText(QStringLiteral("globalHistory.loadFailed")));
                    return;
                }

                const auto loadedCount = result->loadedCount;
                auto items = std::move(result->items);
                if (resetItems) {
                    m_globalHistorySummary = std::move(result->summary);
                    if (afterDelete) m_globalPlaybackHistory.reconcileAfterDeletion(std::move(items));
                    else m_globalPlaybackHistory.setItems(std::move(items));
                } else {
                    m_globalPlaybackHistory.appendItems(std::move(items));
                }
                m_globalHistoryNextStartIndex += loadedCount;
                m_globalHistoryHasMore = loadedCount == pageSize
                    && m_globalHistoryNextStartIndex < m_globalHistorySummary.value(QStringLiteral("total")).toInt();
                m_globalHistoryLoading = false;
                emit globalHistoryStateChanged();
            });
    watcher->setFuture(QtConcurrent::run([privacyMode, startIndex, pageSize, source, resetItems, filter = historyFilter(),
                                          localTitle = trText(QStringLiteral("local.title")),
                                          linkTitle = trText(QStringLiteral("link.title")),
                                          path = m_databasePathOverride]() -> GlobalHistoryPageResult {
        SessionRepository repository(serviceActivationConnectionName(), path);
        GlobalHistoryPageData pageData;
        while (std::ssize(pageData.items) < pageSize) {
            const auto offset = static_cast<int>(pageData.items.size());
            const auto limit = std::min(500, pageSize - offset);
            auto chunk = repository.loadPlaybackHistory(privacyMode, startIndex + offset, limit, source, filter);
            if (!chunk) return std::unexpected(chunk.error());
            std::ranges::move(*chunk, std::back_inserter(pageData.items));
            if (std::ssize(*chunk) < limit) break;
        }
        if (resetItems) {
            const auto days = repository.loadPlaybackHistoryBreakdown(privacyMode, source, filter);
            if (!days) {
                return std::unexpected(days.error());
            }
            pageData.summary = summarizePlaybackHistory(*days, repository.historyRetentionDays());
        }
        pageData.loadedCount = static_cast<int>(pageData.items.size());
        const auto cards = repository.loadAllServiceCards();
        if (!cards) return std::unexpected(cards.error());
        pageData.items = prepareGlobalHistoryItems(std::move(pageData.items), *cards, localTitle, linkTitle);
        return pageData;
    }));
}

std::vector<PlaybackHistoryItem> AppViewModel::prepareGlobalHistoryItems(std::vector<PlaybackHistoryItem> items)
{
    auto cards = m_repository.loadAllServiceCards();
    return prepareGlobalHistoryItems(std::move(items), std::move(cards).value_or(std::vector<ServiceCard> {}),
                                     trText(QStringLiteral("local.title")), trText(QStringLiteral("link.title")));
}

std::vector<PlaybackHistoryItem> AppViewModel::prepareGlobalHistoryItems(
    std::vector<PlaybackHistoryItem> items, const std::vector<ServiceCard>& cards,
    const QString& localTitle, const QString& linkTitle)
{
    QHash<QString, ServiceCard> serviceCards;
    for (const auto& card : cards) {
        serviceCards.insert(card.server.id, card);
    }

    std::vector<PlaybackHistoryItem> visibleItems;
    visibleItems.reserve(items.size());
    for (auto& item : items) {
        if (item.source == PlaybackHistorySource::Unknown || item.id.isEmpty() ||
            item.replayTarget.isEmpty() || !item.playedAt.isValid()) {
            AppLogger::warning(QStringLiteral("global-history"), QStringLiteral("Ignored an invalid playback history record"));
            continue;
        }

        const auto serviceCard = serviceCards.constFind(item.serviceId);
        if (serviceCard != serviceCards.cend()) {
            item.serviceName = serviceCard->server.name;
        }

        switch (item.source) {
        case PlaybackHistorySource::Local: {
            const QFileInfo fileInfo(item.replayTarget);
            item.available = fileInfo.exists() && fileInfo.isFile() && fileInfo.isReadable() &&
                LocalMediaService::isSupportedVideoFile(fileInfo.fileName());
            item.displayTarget = QDir::toNativeSeparators(item.replayTarget);
            if (item.title.trimmed().isEmpty()) {
                item.title = fileInfo.fileName();
            }
            if (item.serviceName.isEmpty()) {
                item.serviceName = localTitle;
            }
            break;
        }
        case PlaybackHistorySource::Link: {
            const auto url = LinkPlaybackService::resolvePlaybackUrl(item.replayTarget);
            item.available = url.has_value();
            if (url) {
                item.displayTarget = LinkPlaybackService::displayAddress(*url);
                if (item.title.trimmed().isEmpty() || item.title == QStringLiteral("Link Playback")) {
                    item.title = LinkPlaybackService::displayName(*url);
                }
            }
            if (item.serviceName.isEmpty() || item.serviceName == QStringLiteral("Link Playback")) {
                item.serviceName = linkTitle;
            }
            break;
        }
        case PlaybackHistorySource::WebDav: {
            const QUrl target(item.replayTarget, QUrl::StrictMode);
            item.available = serviceCard != serviceCards.cend() && target.isValid() &&
                webDavHistoryTargetIsValid(serviceCard->server, target);
            auto displayUrl = target;
            displayUrl.setQuery(QString {});
            displayUrl.setFragment(QString {});
            displayUrl.setUserInfo(QString {});
            item.displayTarget = displayUrl.toDisplayString();
            break;
        }
        case PlaybackHistorySource::Iptv:
        case PlaybackHistorySource::Emby:
        case PlaybackHistorySource::Jellyfin:
            item.available = serviceCard != serviceCards.cend();
            item.displayTarget = item.serviceName;
            break;
        case PlaybackHistorySource::Unknown:
            break;
        }

        if (item.subtitle.isEmpty()) {
            item.subtitle = playbackHistorySourceToString(item.source);
        }
        visibleItems.push_back(std::move(item));
    }
    return visibleItems;
}

std::optional<ServiceCard> AppViewModel::serviceCardForHistory(const QString& serviceId)
{
    const auto cards = m_repository.loadAllServiceCards();
    if (!cards) {
        setError(cards.error());
        return std::nullopt;
    }
    const auto card = std::ranges::find(*cards, serviceId, [](const ServiceCard& value) {
        return value.server.id;
    });
    return card == cards->cend() ? std::nullopt : std::optional<ServiceCard> { *card };
}

bool AppViewModel::webDavHistoryTargetIsValid(const ServerConfig& server, const QUrl& target)
{
    if (!target.isValid() || target.isRelative() || !target.userInfo().isEmpty()) {
        return false;
    }
    const auto base = ensureDirectoryUrl(QUrl(server.baseUrl)).adjusted(QUrl::NormalizePathSegments);
    const auto normalizedTarget = target.adjusted(QUrl::NormalizePathSegments);
    const auto defaultPort = [](const QUrl& url) {
        return url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0 ? 443 : 80;
    };
    if (!base.isValid() || normalizedTarget.scheme().compare(base.scheme(), Qt::CaseInsensitive) != 0 ||
        normalizedTarget.host().compare(base.host(), Qt::CaseInsensitive) != 0 ||
        normalizedTarget.port(defaultPort(normalizedTarget)) != base.port(defaultPort(base))) {
        return false;
    }
    const auto basePath = ensureDirectoryUrl(base).path(QUrl::FullyEncoded);
    const auto targetPath = normalizedTarget.path(QUrl::FullyEncoded);
    return targetPath.startsWith(basePath);
}

bool AppViewModel::playGlobalHistory(const QString& recordId)
{
    invalidateMediaServerPlaybackRequest();
    ++m_globalHistoryReplayGeneration;
    m_pendingHistoryReplay.reset();
    clearError();
    const auto* storedItem = m_globalPlaybackHistory.itemById(recordId);
    if (!storedItem) {
        refreshGlobalHistory();
        setError(trText(QStringLiteral("globalHistory.invalid")));
        return false;
    }
    const auto item = *storedItem;
    const auto startPositionSeconds = item.completed ? 0 : item.positionSeconds;

    switch (item.source) {
    case PlaybackHistorySource::Local: {
        const auto resolved = LocalMediaService::resolveVideoFile(QUrl::fromLocalFile(item.replayTarget));
        if (!resolved) {
            setError(trText(QStringLiteral("globalHistory.localUnavailable")));
            return false;
        }
        startLocalVideoPlayback(*resolved, item.title, false, -1.0, startPositionSeconds);
        return true;
    }
    case PlaybackHistorySource::Link: {
        const auto playbackUrl = LinkPlaybackService::resolvePlaybackUrl(item.replayTarget);
        if (!playbackUrl) {
            setError(trText(QStringLiteral("globalHistory.linkExpired")));
            return false;
        }
        setLinkPlaybackAddress(playbackUrl->toString(QUrl::FullyEncoded));
        return startLinkPlayback(*playbackUrl, startPositionSeconds);
    }
    case PlaybackHistorySource::Iptv: {
        const auto card = serviceCardForHistory(item.serviceId);
        if (!card || card->server.serviceType != ServiceType::IPTV) {
            setError(trText(QStringLiteral("globalHistory.serviceUnavailable")));
            return false;
        }
        loadIptvService(*card);
        const auto channel = std::ranges::find(m_allIptvChannels, item.replayTarget, &IptvChannel::id);
        if (channel == m_allIptvChannels.cend()) {
            setError(trText(QStringLiteral("globalHistory.channelUnavailable")));
            return false;
        }
        startIptvChannelPlayback(*channel);
        return true;
    }
    case PlaybackHistorySource::WebDav: {
        const auto card = serviceCardForHistory(item.serviceId);
        const QUrl target(item.replayTarget, QUrl::StrictMode);
        if (!card || card->server.serviceType != ServiceType::WebDAV ||
            !webDavHistoryTargetIsValid(card->server, target)) {
            setError(trText(QStringLiteral("globalHistory.webDavUnavailable")));
            return false;
        }
        const auto password = loadWebDavPassword(card->server);
        if (!password) {
            m_pendingHistoryReplay = item;
            setPendingServiceCard(*card);
            setServerUrl(card->server.baseUrl);
            setServerName(card->server.name);
            setUsername(card->server.username);
            setServiceType(serviceTypeToString(card->server.serviceType));
            emit passwordRequired(card->server.name, card->server.username);
            return true;
        }
        startWebDavHistoryPlayback(*card, *password, item);
        return true;
    }
    case PlaybackHistorySource::Emby:
    case PlaybackHistorySource::Jellyfin:
        return replayMediaServerHistory(item);
    case PlaybackHistorySource::Unknown:
        break;
    }

    setError(trText(QStringLiteral("globalHistory.invalid")));
    return false;
}

void AppViewModel::deleteGlobalHistory(const QString& recordId)
{
    clearError();
    const auto* item = m_globalPlaybackHistory.itemById(recordId);
    const auto source = item ? item->source : PlaybackHistorySource::Unknown;
    if (!item || m_globalHistoryLoading || m_historyBatchBusy) return;
    if (auto result = m_repository.deletePlaybackHistoryBatch({recordId}, m_privacyMode, selectedGlobalHistorySource(), historyFilter()); !result) {
        AppLogger::warning(QStringLiteral("global-history"),
                           QStringLiteral("Delete playback history failed: %1").arg(result.error()));
        setError(trText(QStringLiteral("globalHistory.deleteFailed")));
        return;
    }
    if (source == PlaybackHistorySource::Link) {
        refreshLinkPlaybackHistory();
    }
    loadGlobalHistoryPage(HistoryLoad::AfterDelete);
}

std::expected<std::vector<PlaybackHistoryItem>, QString> AppViewModel::findInvalidHistory(
    SessionRepository& repository, bool includePrivate, PlaybackHistorySource source, const QSet<QString>& restrictTo,
    PlaybackHistoryFilter filter)
{
    auto cards = repository.loadAllServiceCards();
    if (!cards) return std::unexpected(cards.error());
    QHash<QString, ServerConfig> servers;
    for (const auto& card : *cards) servers.insert(card.server.id, card.server);

    // Only local evidence qualifies. Never probe a remote service or treat a
    // disconnected drive, hidden service or inaccessible directory as deleted.
    const auto invalid = [&servers](const PlaybackHistoryItem& item) {
        if (item.serviceHidden) return false;
        switch (item.source) {
        case PlaybackHistorySource::Local: {
            const QFileInfo file(item.replayTarget);
            if (!file.isAbsolute() || file.exists()) return false;
            const QFileInfo parent(file.absolutePath());
            return parent.isDir() && parent.isReadable();
        }
        case PlaybackHistorySource::Link:
            return !LinkPlaybackService::resolvePlaybackUrl(item.replayTarget);
        case PlaybackHistorySource::WebDav: {
            const auto server = servers.constFind(item.serviceId);
            return server == servers.cend() || !webDavHistoryTargetIsValid(*server, QUrl(item.replayTarget, QUrl::StrictMode));
        }
        case PlaybackHistorySource::Emby:
        case PlaybackHistorySource::Jellyfin:
        case PlaybackHistorySource::Iptv:
            return !servers.contains(item.serviceId);
        case PlaybackHistorySource::Unknown:
            return false;
        }
        return false;
    };

    std::vector<PlaybackHistoryItem> candidates;
    constexpr int pageSize = 500;
    for (int offset = 0; ; offset += pageSize) {
        auto page = repository.loadPlaybackHistory(includePrivate, offset, pageSize, source, filter);
        if (!page) return std::unexpected(page.error());
        for (auto& item : *page) {
            if ((!restrictTo.isEmpty() && !restrictTo.contains(item.id)) || !invalid(item)) continue;
            item.replayTarget.clear();
            candidates.push_back(std::move(item));
        }
        if (page->size() < pageSize) break;
    }
    return candidates;
}

void AppViewModel::cancelHistoryBatch()
{
    ++m_historyBatchGeneration;
    if (m_historyBatchPreview.count()) m_historyBatchPreview.clear();
}

void AppViewModel::previewHistoryBatch(bool invalidOnly)
{
    if (m_currentView != QStringLiteral("globalHistory") || m_globalHistoryLoading || m_historyBatchBusy) return;
    clearError();
    cancelHistoryBatch();
    m_historyBatchInvalidOnly = invalidOnly;
    if (!invalidOnly) {
        if (!m_globalPlaybackHistory.selectedCount()) return;
        m_historyBatchPreview.setItems(m_globalPlaybackHistory.selectedItems());
        m_historyBatchPreview.selectLoaded(true);
        emit historyBatchReady(false);
        return;
    }
    m_historyBatchBusy = true;
    emit historyBatchBusyChanged();
    using Result = std::expected<std::vector<PlaybackHistoryItem>, QString>;
    auto* watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation = m_historyBatchGeneration]() {
        auto result = watcher->future().takeResult();
        watcher->deleteLater();
        m_historyBatchBusy = false;
        emit historyBatchBusyChanged();
        if (generation != m_historyBatchGeneration) return;
        if (!result) {
            AppLogger::warning(QStringLiteral("global-history"), QStringLiteral("Invalid history scan failed: %1").arg(result.error()));
            setError(trText(QStringLiteral("globalHistory.loadFailed")));
            return;
        }
        m_historyBatchPreview.setItems(std::move(*result));
        m_historyBatchPreview.selectLoaded(true);
        emit historyBatchReady(true);
    });
    watcher->setFuture(QtConcurrent::run([path = m_databasePathOverride, privacy = m_privacyMode,
                                          source = selectedGlobalHistorySource(), filter = historyFilter()] {
        SessionRepository repository(serviceActivationConnectionName(), path);
        return findInvalidHistory(repository, privacy, source, {}, filter);
    }));
}

void AppViewModel::confirmHistoryBatch()
{
    if (m_currentView != QStringLiteral("globalHistory") || m_historyBatchBusy || m_globalHistoryLoading
        || !m_historyBatchPreview.selectedCount()) return;
    const auto ids = m_historyBatchPreview.selectedIds();
    m_historyBatchPreview.clear();
    m_historyBatchBusy = true;
    emit historyBatchBusyChanged();
    using Result = std::expected<int, QString>;
    auto* watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation = m_historyBatchGeneration]() {
        const auto result = watcher->result();
        watcher->deleteLater();
        m_historyBatchBusy = false;
        emit historyBatchBusyChanged();
        if (!result) {
            AppLogger::warning(QStringLiteral("global-history"), QStringLiteral("Batch removal failed: %1").arg(result.error()));
            if (generation == m_historyBatchGeneration) setError(trText(QStringLiteral("globalHistory.batchFailed")));
            return;
        }
        const bool stillOnPage = generation == m_historyBatchGeneration;
        refreshLinkPlaybackHistory();
        loadGlobalHistoryPage(stillOnPage ? HistoryLoad::AfterDelete : HistoryLoad::Reset);
        if (!m_globalHistoryDates.isEmpty()) loadGlobalHistoryManagementDates();
        if (stillOnPage) emit historyBatchFinished(*result);
    });
    watcher->setFuture(QtConcurrent::run([path = m_databasePathOverride, privacy = m_privacyMode,
                                          source = selectedGlobalHistorySource(), cleanup = m_historyBatchInvalidOnly,
                                          filter = historyFilter(), ids]() -> Result {
        SessionRepository repository(serviceActivationConnectionName(), path);
        if (!cleanup) return repository.deletePlaybackHistoryBatch(ids, privacy, source, filter);
        // A file may have been restored while the confirmation was open.
        const auto invalid = findInvalidHistory(repository, privacy, source, ids, filter);
        if (!invalid) return std::unexpected(invalid.error());
        QSet<QString> confirmed;
        for (const auto& item : *invalid) confirmed.insert(item.id);
        return repository.deletePlaybackHistoryBatch(confirmed, privacy, source, filter);
    }));
}

void AppViewModel::openGlobalHistoryManagement()
{
    clearError();
    loadGlobalHistoryManagementDates();
}

void AppViewModel::selectGlobalHistoryManagementDate(const QString& date)
{
    const auto normalized = date.trimmed();
    if (normalized.isEmpty() || !m_globalHistoryDates.contains(normalized)) {
        return;
    }
    loadGlobalHistoryManagementDate(normalized);
}

void AppViewModel::deleteGlobalHistoryManagementDate()
{
    if (m_globalHistoryManagementLoading || m_globalHistoryManagementDate.isEmpty()) {
        return;
    }

    clearError();
    const auto date = QDate::fromString(m_globalHistoryManagementDate, Qt::ISODate);
    if (!date.isValid()) {
        setError(trText(QStringLiteral("globalHistory.managementInvalidDate")));
        return;
    }

    if (auto result = m_repository.deletePlaybackHistoryForDate(m_privacyMode, date); !result) {
        AppLogger::warning(QStringLiteral("global-history"),
                           QStringLiteral("Delete playback history for %1 failed: %2")
                               .arg(m_globalHistoryManagementDate, result.error()));
        setError(trText(QStringLiteral("globalHistory.managementDeleteFailed")));
        return;
    }

    loadGlobalHistoryManagementDates();
    refreshGlobalHistory();
}

void AppViewModel::loadGlobalHistoryManagementDates()
{
    m_globalHistoryManagementLoading = true;
    emit globalHistoryManagementChanged();

    const auto result = m_repository.loadPlaybackHistoryDates(m_privacyMode);
    if (!result) {
        m_globalHistoryDates.clear();
        m_globalHistoryManagementDate.clear();
        m_globalHistoryDayItems.clear();
        m_globalHistoryManagementLoading = false;
        emit globalHistoryManagementChanged();
        AppLogger::warning(QStringLiteral("global-history"),
                           QStringLiteral("Load playback history dates failed: %1").arg(result.error()));
        setError(trText(QStringLiteral("globalHistory.managementLoadFailed")));
        return;
    }

    m_globalHistoryDates = *result;
    if (!m_globalHistoryDates.contains(m_globalHistoryManagementDate)) {
        m_globalHistoryManagementDate = m_globalHistoryDates.isEmpty()
            ? QString {}
            : m_globalHistoryDates.front();
    }
    emit globalHistoryManagementChanged();

    if (m_globalHistoryManagementDate.isEmpty()) {
        m_globalHistoryDayItems.clear();
        m_globalHistoryManagementLoading = false;
        emit globalHistoryManagementChanged();
        return;
    }
    loadGlobalHistoryManagementDate(m_globalHistoryManagementDate);
}

void AppViewModel::loadGlobalHistoryManagementDate(const QString& date)
{
    const auto normalized = date.trimmed();
    if (normalized.isEmpty() || !m_globalHistoryDates.contains(normalized)) {
        return;
    }

    m_globalHistoryManagementLoading = true;
    m_globalHistoryManagementDate = normalized;
    emit globalHistoryManagementChanged();

    const auto parsedDate = QDate::fromString(normalized, Qt::ISODate);
    const auto result = m_repository.loadPlaybackHistoryForDate(m_privacyMode, parsedDate);
    if (!result) {
        m_globalHistoryDayItems.clear();
        m_globalHistoryManagementLoading = false;
        emit globalHistoryManagementChanged();
        AppLogger::warning(QStringLiteral("global-history"),
                           QStringLiteral("Load playback history for %1 failed: %2")
                               .arg(normalized, result.error()));
        setError(trText(QStringLiteral("globalHistory.managementLoadFailed")));
        return;
    }

    m_globalHistoryDayItems.setItems(prepareGlobalHistoryItems(std::move(*result)));
    m_globalHistoryManagementLoading = false;
    emit globalHistoryManagementChanged();
}

void AppViewModel::cancelPendingHistoryReplay()
{
    invalidateMediaServerPlaybackRequest();
    ++m_globalHistoryReplayGeneration;
    m_pendingHistoryReplay.reset();
}

bool AppViewModel::replayMediaServerHistory(const PlaybackHistoryItem& historyItem)
{
    const auto card = serviceCardForHistory(historyItem.serviceId);
    const auto expectedType = historyItem.source == PlaybackHistorySource::Jellyfin
        ? ServiceType::Jellyfin
        : ServiceType::Emby;
    if (!card || card->server.serviceType != expectedType) {
        setError(trText(QStringLiteral("globalHistory.serviceUnavailable")));
        return false;
    }

    const auto cached = m_serviceCredentials.lookup(card->server);
    SessionRepository::TokenHint hint{cached.reference, cached.value};
    const auto sessionResult = m_repository.loadSession(card->server.id, &hint);
    if (!sessionResult) {
        setError(sessionResult.error());
        return false;
    }
    if (!sessionResult->has_value()) {
        m_pendingHistoryReplay = historyItem;
        setPendingServiceCard(*card);
        setServerUrl(card->server.baseUrl);
        setServerName(card->server.name);
        setUsername(card->server.username);
        setServiceType(serviceTypeToString(card->server.serviceType));
        setTrustSelfSignedCertificate(card->server.trustSelfSignedCertificate);
        setAutoLogin(card->server.autoLogin);
        emit passwordRequired(card->server.name, card->server.username);
        return true;
    }

    if (!hint.reference.isEmpty()) {
        m_serviceCredentials.remember((**sessionResult).server, hint.token, hint.reference);
    }
    clearIptvState();
    clearWebDavState();
    setSession(**sessionResult);
    auto* client = clientFor(m_session->server.serviceType);
    if (!client) {
        setError(trText(QStringLiteral("globalHistory.serviceUnavailable")));
        return false;
    }

    const auto generation = ++m_globalHistoryReplayGeneration;
    const auto historyCopy = historyItem;
    setLoading(true);
    client->fetchItemDetails(*m_session,
                             historyItem.replayTarget,
                             [this, generation, historyCopy](std::expected<MediaItem, NetworkError> result) {
        if (generation != m_globalHistoryReplayGeneration) {
            return;
        }
        setLoading(false);
        if (!result) {
            if (result.error().kind == NetworkErrorKind::Http && credentialsRejected(result.error())) {
                m_serviceCredentials.forget(historyCopy.serviceId);
                const auto card = serviceCardForHistory(historyCopy.serviceId);
                if (card) {
                    m_pendingHistoryReplay = historyCopy;
                    setPendingServiceCard(*card);
                    emit passwordRequired(card->server.name, card->server.username);
                    return;
                }
            }
            AppLogger::warning(QStringLiteral("global-history"),
                               QStringLiteral("Fetch history media details failed: %1")
                                   .arg(displayNetworkError(result.error())));
            setError(displayNetworkError(result.error()));
            return;
        }

        result->playbackPositionTicks = historyCopy.completed
            ? 0
            : std::max<qint64>(0, historyCopy.positionSeconds) * playbackTicksPerSecond;
        m_selectedItem = std::move(*result);
        clearSeriesDetails();
        syncSelectedPeople();
        emit selectedItemChanged();
        playSelectedItem();
    });
    return true;
}

void AppViewModel::playIptvChannel(int row)
{
    clearError();
    const auto channel = m_iptvChannels.channelAt(row);
    if (!channel) {
        return;
    }

    startIptvChannelPlayback(*channel);
}

void AppViewModel::startIptvChannelPlayback(const IptvChannel& channel, const QString& selectionId, bool preserveAttempts)
{
    const auto stored = std::ranges::find(m_allIptvChannels, channel.id, &IptvChannel::id);
    const auto candidates = IptvStreamSelector::candidates(
        stored == m_allIptvChannels.end() ? channel : *stored, m_iptvStreamPreference);
    if (candidates.empty()) { setError(QStringLiteral("IPTV channel has no playback streams")); return; }
    const auto chosen = selectionId.isEmpty() ? candidates.begin() :
        std::ranges::find_if(candidates, [&](const auto& value) { return IptvStreamSelector::selectionId(value) == selectionId; });
    if (chosen == candidates.end()) return;
    const auto selected = *chosen;
    const auto selectedUrl = selected.playbackUrl;
    const auto playbackUrl = QUrl(selectedUrl);
    if (!playbackUrl.isValid() || selectedUrl.isEmpty()) {
        setError(QStringLiteral("IPTV channel URL is invalid"));
        return;
    }
    const auto previousUrl = m_currentPlaybackUrl;
    auto attempts = preserveAttempts ? m_attemptedIptvStreams : QSet<QString> {};
    clearCurrentPlayback();
    clearError();
    m_attemptedIptvStreams = std::move(attempts);
    m_attemptedIptvStreams.insert(selected.playbackUrl);
    m_currentIptvChannelId = channel.id;
    m_currentIptvSourceUrl = selected.sourceUrl;
    m_currentIptvSelectionId = IptvStreamSelector::selectionId(selected);
    scheduleIptvProbes(true);
    m_iptvStartupTimer.start();

    setForegroundPlaybackActive(true);
    m_playbackOrigin = PlaybackOrigin::Iptv;
    m_currentPlaybackUrl = playbackUrl.scheme().isEmpty() ? QUrl::fromLocalFile(selectedUrl) : playbackUrl;
    m_currentIptvChannelId = channel.id;
    m_currentMediaSourceId.clear();
    m_currentPlaySessionId.clear();
    m_currentPlaybackStartSeconds = 0.0;
    m_lastPlaybackReportSeconds = -1.0;
    m_playbackStartedReported = false;

    MediaItem item;
    item.id = channel.id;
    item.name = channel.name;
    item.itemType = QStringLiteral("IPTV");
    item.imageUrl = channel.logoUrl;
    item.genres = channel.groupName;
    m_selectedItem = std::move(item);
    clearSeriesDetails();
    syncSelectedPeople();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("player"));
    if (previousUrl == m_currentPlaybackUrl) emit iptvStreamReloadRequested();
    AppLogger::info(QStringLiteral("iptv"), QStringLiteral("Opening IPTV channel playback"));
}

void AppViewModel::retryIptvPlayback()
{
    if (!iptvPlaybackActive() || m_currentView != QStringLiteral("player") || m_iptvFailurePending) return;
    const auto channel = std::ranges::find(m_allIptvChannels, m_currentIptvChannelId, &IptvChannel::id);
    if (channel == m_allIptvChannels.end()) return;
    auto info = std::ranges::find(channel->streamInfo, m_currentIptvSourceUrl, &IptvStreamInfo::url);
    if (info == channel->streamInfo.end()) {
        channel->streamInfo.push_back({.url = m_currentIptvSourceUrl});
        info = std::prev(channel->streamInfo.end());
    }
    const auto now = QDateTime::currentDateTimeUtc();
    bool variantFailure = false;
    for (auto& variant : info->variants) {
        const IptvStreamSelector::Selection candidate {.sourceUrl = m_currentIptvSourceUrl, .playbackUrl = variant.url};
        if (IptvStreamSelector::selectionId(candidate) != m_currentIptvSelectionId) continue;
        variant.failedAt = now;
        variantFailure = true;
    }
    if (!variantFailure) info->available = false;
    info->state = QStringLiteral("playback-failed");
    info->checkedAt = now;
    persistIptvMetadata(*channel);
    emit iptvPlaybackStreamsChanged();
    const auto candidates = IptvStreamSelector::candidates(*channel, m_iptvStreamPreference);
    const auto next = std::ranges::find_if(candidates, [this](const auto& value) {
        return !m_attemptedIptvStreams.contains(value.playbackUrl);
    });
    if (next == candidates.end()) {
        setError(trText(QStringLiteral("iptv.allStreamsFailed")) +
            (m_iptvLastPlaybackError.isEmpty() ? QString {} : QStringLiteral("\n") + m_iptvLastPlaybackError));
        return;
    }
    m_iptvFailurePending = true;
    const auto id = IptvStreamSelector::selectionId(*next);
    const auto channelId = channel->id;
    const auto generation = m_iptvPlaybackGeneration;
    AppLogger::info(QStringLiteral("iptv"), QStringLiteral("Playback stream failed; trying another stream"));
    // Avoid replacing media synchronously while PlayerController is draining END_FILE.
    QTimer::singleShot(0, this, [this, id, channelId, generation] {
        if (generation != m_iptvPlaybackGeneration || !m_iptvFailurePending || !iptvPlaybackActive()) return;
        const auto channel = std::ranges::find(m_allIptvChannels, channelId, &IptvChannel::id);
        if (channel != m_allIptvChannels.end()) startIptvChannelPlayback(*channel, id, true);
    });
}

void AppViewModel::persistIptvMetadata(const IptvChannel& channel)
{
    auto snapshot = channel;
    if (snapshot.playlistId.isEmpty() && m_currentIptvPlaylist)
        snapshot.playlistId = m_currentIptvPlaylist->id;
    if (snapshot.playlistId.isEmpty()) return;
    const auto key = snapshot.playlistId + QLatin1Char('/') + snapshot.id;
    m_pendingIptvMetadata.insert(key, std::move(snapshot));
    if (!m_iptvMetadataTimer.isActive()) m_iptvMetadataTimer.start();
}

void AppViewModel::scheduleIptvProbes(bool includeAllCurrentChannelSources)
{
    if (!m_currentIptvCard || m_allIptvChannels.empty()) return;
    constexpr size_t maximumQueuedSources = 36;
    if (includeAllCurrentChannelSources) {
        m_iptvProbe.cancel();
        m_iptvProbeInFlight = false;
        m_iptvProbeActiveUrl.clear();
        m_iptvProbeQueue.clear();
    }
    QSet<QString> queuedKeys {m_iptvProbeActiveUrl};
    for (const auto& request : m_iptvProbeQueue) queuedKeys.insert(request.url.toString());
    const bool detailed = includeAllCurrentChannelSources && m_iptvStreamMenuVisible;
    auto enqueue = [this, &queuedKeys, detailed](const IptvChannel& channel) {
        const auto urls = channel.streamUrls.isEmpty() ? QStringList {channel.streamUrl} : channel.streamUrls;
        for (const auto& source : urls) {
            if (!detailed && m_iptvProbeQueue.size() >= maximumQueuedSources) break;
            const QUrl url(source);
            if (!url.isValid() || url.host().isEmpty() ||
                (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))) continue;
            const auto key = url.toString();
            const auto info = std::ranges::find(channel.streamInfo, key, &IptvStreamInfo::url);
            if (queuedKeys.contains(key)) continue;
            if (info != channel.streamInfo.end() && IptvStreamSelector::fresh(*info)) {
                const auto needsQuality = info->width <= 0 || info->height <= 0 ||
                    std::ranges::any_of(info->variants, [](const auto& variant) { return variant.width <= 0 || variant.height <= 0; });
                const auto age = info->qualityCheckedAt.secsTo(QDateTime::currentDateTimeUtc());
                const auto recentlyMeasured = info->qualityCheckedAt.isValid() && age >= 0 && age < 60;
                if (!detailed || !needsQuality || recentlyMeasured || !info->available) continue;
            }
            m_iptvProbeQueue.push_back({channel.id, url, detailed});
            queuedKeys.insert(key);
        }
    };
    if (includeAllCurrentChannelSources) {
        const auto current = std::ranges::find(m_allIptvChannels, m_currentIptvChannelId, &IptvChannel::id);
        if (current != m_allIptvChannels.end()) enqueue(*current);
    } else {
        for (int row = 0; row < std::min(12, m_iptvChannels.count()); ++row) {
            const auto visible = m_iptvChannels.channelAt(row);
            if (visible) {
                const auto channel = std::ranges::find(m_allIptvChannels, visible->id, &IptvChannel::id);
                if (channel != m_allIptvChannels.end()) enqueue(*channel);
            }
        }
    }
    m_iptvProbeDetailed = detailed;
    emit iptvPlaybackStreamsChanged();
    QTimer::singleShot(0, this, &AppViewModel::startNextIptvProbe);
}

void AppViewModel::startNextIptvProbe()
{
    if (m_iptvProbeInFlight || m_iptvProbeQueue.empty()) return;
    const auto request = std::move(m_iptvProbeQueue.front());
    m_iptvProbeQueue.erase(m_iptvProbeQueue.begin());
    m_iptvProbeInFlight = true;
    m_iptvProbeActiveUrl = request.url.toString();
    // A queued source may have gained real playback metadata in the meantime.
    const auto channel = std::ranges::find(m_allIptvChannels, request.channelId, &IptvChannel::id);
    if (channel != m_allIptvChannels.end()) {
        const auto info = std::ranges::find(channel->streamInfo, m_iptvProbeActiveUrl, &IptvStreamInfo::url);
        if (info != channel->streamInfo.end() && info->state == QStringLiteral("playback") &&
            info->width > 0 && info->height > 0 && IptvStreamSelector::fresh(*info) && info->variants.empty()) {
            m_iptvProbeInFlight = false;
            m_iptvProbeActiveUrl.clear();
            QTimer::singleShot(0, this, &AppViewModel::startNextIptvProbe);
            return;
        }
    }
    m_iptvProbe.probe(request.channelId, request.url, m_iptvStreamPreference, request.detailed);
    emit iptvPlaybackStreamsChanged();
}

void AppViewModel::reportIptvPlaybackInfo(const QString& channelId,
                                          const QString& resolution,
                                          const QString& codec,
                                          const QString& bitrate)
{
    if (!m_currentIptvPlaylist || channelId.isEmpty() || channelId != m_currentIptvChannelId
        || resolution.isEmpty()) return;
    auto it = std::ranges::find(m_allIptvChannels, channelId, &IptvChannel::id);
    if (it == m_allIptvChannels.end()) return;

    if (!IptvStreamWorkflow::applyPlayback(*it, m_currentIptvSourceUrl,
            m_currentPlaybackUrl.toString(), resolution, codec, bitrate)) return;
    m_iptvChannels.updateChannelProbe(channelId, it->width, it->height, it->bitrate, codec, it->probeState);
    persistIptvMetadata(*it);
    emit iptvPlaybackStreamsChanged();
}

void AppViewModel::openWebDavItem(int row)
{
    clearError();
    const auto item = m_webDavItems.itemAt(row);
    if (!item) {
        return;
    }
    m_webDav.openItemByUrl(WebDavItemListModel::canonicalUrlKey(item->url));
}

void AppViewModel::openWebDavVideoItem(const WebDavItem& item, qint64 resumeSeconds)
{
    clearError();
    if (!item.playable || !m_currentWebDavCard) {
        return;
    }
    if (item.encryptedHls) {
        invalidateMediaServerPlaybackRequest();
        const auto generation = ++m_encryptedHlsPrepareGeneration;
        const auto serverId = m_currentWebDavCard->server.id;
        m_encryptedHlsPreparing = true;
        setLoading(true);
        const auto prepareTitle = (m_webDavShowM3u8sSourceFileName && !item.sourceFileName.isEmpty())
            ? item.sourceFileName
            : item.name;
        m_webDav.cancelPendingCoverDownloads();
        m_webDav.setPlaybackPreparing(true, item.url, prepareTitle);
        m_encryptedHlsPlaybackProxy.prepareStream(
            m_currentWebDavCard->server,
            m_webDavPassword,
            item.url,
            [this, generation, serverId, item, resumeSeconds](EncryptedHlsPrepareResult result) {
                const bool isCurrentGeneration = generation == m_encryptedHlsPrepareGeneration;
                if (!isCurrentGeneration || !m_currentWebDavCard ||
                    m_currentWebDavCard->server.id != serverId) {
                    if (result) {
                        m_encryptedHlsPlaybackProxy.revoke(result->sessionId);
                    }
                    if (isCurrentGeneration) {
                        m_encryptedHlsPreparing = false;
                        setLoading(false);
                        m_webDav.setPlaybackPreparing(false);
                    }
                    return;
                }
                m_encryptedHlsPreparing = false;
                setLoading(false);
                m_webDav.setPlaybackPreparing(false);
                if (!result) {
                    setError(result.error());
                    return;
                }
                auto resolvedItem = item;
                if (!result->displayName.isEmpty()) {
                    resolvedItem.name = result->displayName;
                }
                startWebDavVideoPlayback(resolvedItem, result->url, result->sessionId, resumeSeconds);
            });
        return;
    }

    const auto proxyUrl = m_webDavPlaybackProxy.streamUrlFor(m_currentWebDavCard->server,
                                                              m_webDavPassword,
                                                              item.url);
    startWebDavVideoPlayback(item, proxyUrl, {}, resumeSeconds);
}

void AppViewModel::startWebDavVideoPlayback(const WebDavItem& item,
                                            const QUrl& proxyUrl,
                                            const QString& encryptedSessionId,
                                            qint64 startSeconds)
{
    if (m_webDavAudioPlaybackActive) {
        clearWebDavAudioPlayback();
    }
    clearCurrentPlayback();
    setForegroundPlaybackActive(true);
    m_playbackOrigin = PlaybackOrigin::WebDav;
    m_currentPlaybackUrl = proxyUrl;
    m_currentIptvChannelId.clear();
    if (encryptedSessionId.isEmpty()) {
        m_webDavPlaybackStreamId = proxyUrl.path().section(QLatin1Char('/'), 1, 1);
    } else {
        m_encryptedHlsPlaybackSessionId = encryptedSessionId;
    }
    m_playbackHttpUsername.clear();
    m_playbackHttpPassword.clear();
    m_playbackAllowInsecureTls = false;
    m_currentMediaSourceId.clear();
    m_currentPlaySessionId.clear();
    m_currentPlaybackStartSeconds = static_cast<double>(std::max<qint64>(0, startSeconds));
    m_lastPlaybackReportSeconds = -1.0;
    m_playbackStartedReported = false;

    MediaItem media;
    media.id = WebDavItemListModel::canonicalUrlKey(item.url);
    media.name = item.name;
    media.itemType = QStringLiteral("WebDAV");
    media.overview = item.contentType;
    m_selectedItem = std::move(media);
    clearSeriesDetails();
    syncSelectedPeople();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("player"));
}

void AppViewModel::startWebDavHistoryPlayback(const ServiceCard& card,
                                              const QString& password,
                                              const PlaybackHistoryItem& historyItem)
{
    const QUrl remoteUrl(historyItem.replayTarget, QUrl::StrictMode);
    if (!webDavHistoryTargetIsValid(card.server, remoteUrl)) {
        setError(trText(QStringLiteral("globalHistory.webDavUnavailable")));
        return;
    }

    if (remoteUrl.path().endsWith(QStringLiteral(".m3u8s"), Qt::CaseInsensitive) ||
        remoteUrl.path().endsWith(QStringLiteral(".m3u8sp"), Qt::CaseInsensitive)) {
        invalidateMediaServerPlaybackRequest();
        const auto generation = ++m_encryptedHlsPrepareGeneration;
        m_encryptedHlsPreparing = true;
        setLoading(true);
        m_encryptedHlsPlaybackProxy.prepareStream(
            card.server,
            password,
            remoteUrl,
            [this, generation, card, password, historyItem, remoteUrl](EncryptedHlsPrepareResult result) {
                if (generation != m_encryptedHlsPrepareGeneration) {
                    if (result) {
                        m_encryptedHlsPlaybackProxy.revoke(result->sessionId);
                    }
                    return;
                }
                m_encryptedHlsPreparing = false;
                setLoading(false);
                if (!result) {
                    setError(result.error());
                    return;
                }
                finishWebDavHistoryPlayback(card,
                                            password,
                                            historyItem,
                                            remoteUrl,
                                            result->url,
                                            result->sessionId);
            });
        return;
    }

    const auto proxyUrl = m_webDavPlaybackProxy.streamUrlFor(card.server, password, remoteUrl);
    finishWebDavHistoryPlayback(card, password, historyItem, remoteUrl, proxyUrl);
}

void AppViewModel::finishWebDavHistoryPlayback(const ServiceCard& card,
                                               const QString& password,
                                               const PlaybackHistoryItem& historyItem,
                                               const QUrl& remoteUrl,
                                               const QUrl& proxyUrl,
                                               const QString& encryptedSessionId)
{
    cancelWebDavUploadPreparation();
    clearCurrentPlayback();
    m_session.reset();
    clearIptvState();
    m_currentWebDavCard = card;
    m_webDavPassword = password;
    m_webDavHistory.clear();
    m_webDavCurrentUrl = ensureDirectoryUrl(QUrl(card.server.baseUrl));
    m_webDavDirectoryItems.clear();
    m_webDavAudioQueue.clear();
    m_webDavItems.clear();

    m_playbackOrigin = PlaybackOrigin::WebDav;
    m_currentPlaybackUrl = proxyUrl;
    m_currentIptvChannelId.clear();
    if (encryptedSessionId.isEmpty()) {
        m_webDavPlaybackStreamId = proxyUrl.path().section(QLatin1Char('/'), 1, 1);
    } else {
        m_encryptedHlsPlaybackSessionId = encryptedSessionId;
    }
    m_playbackHttpUsername.clear();
    m_playbackHttpPassword.clear();
    m_playbackAllowInsecureTls = false;
    m_currentMediaSourceId.clear();
    m_currentPlaySessionId.clear();
    m_currentPlaybackStartSeconds = historyItem.completed
        ? 0
        : std::max<qint64>(0, historyItem.positionSeconds);
    m_lastPlaybackReportSeconds = -1.0;
    m_playbackStartedReported = false;

    MediaItem media;
    media.id = remoteUrl.toString(QUrl::FullyEncoded);
    media.name = historyItem.title;
    const auto audioPlayback = historyItem.subtitle.contains(QStringLiteral("Audio"), Qt::CaseInsensitive);
    media.itemType = audioPlayback
        ? QStringLiteral("WebDAV Audio")
        : QStringLiteral("WebDAV");
    media.overview = historyItem.displayTarget;
    m_selectedItem = std::move(media);
    clearSeriesDetails();
    syncSelectedPeople();

    m_webDavAudioPlaybackActive = audioPlayback;
    m_webDavAudioCurrentIndex = audioPlayback ? 0 : -1;
    if (audioPlayback) {
        m_webDavAudioQueue.push_back(WebDavItem {
            .name = historyItem.title,
            .url = remoteUrl,
            .contentType = QStringLiteral("audio/*"),
            .playable = true,
            .audioPlayable = true,
        });
    }
    setForegroundPlaybackActive(true);
    emit loggedInChanged();
    emit currentUserChanged();
    emit currentServerChanged();
    emit webDavCurrentPathChanged();
    emit webDavAudioPlaybackChanged();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("player"));
    AppLogger::info(QStringLiteral("global-history"), QStringLiteral("Replaying a WebDAV history item"));
}

void AppViewModel::startWebDavAudioPlayback(int row)
{
    if (!m_currentWebDavCard && !m_navidrome.active()) {
        return;
    }
    if (!m_navidrome.active() && m_webDavAudioQueue.empty()) {
        rebuildWebDavAudioQueue(m_webDavDirectoryItems);
    }
    const auto index = row >= 0 ? row : 0;
    if (index >= webDavAudioQueueCount()) {
        return;
    }
    m_webDavAudioPlaybackActive = true;
    m_webDavAudioCurrentIndex = index;
    emit webDavAudioPlaybackChanged();
    playWebDavAudioTrack(index);
    if (m_webDavAudioPlaybackActive) setCurrentView(QStringLiteral("player"));
}

void AppViewModel::advanceWebDavAudioPlayback(bool reachedEnd, bool failed)
{
    if (!m_webDavAudioPlaybackActive || (!reachedEnd && !failed)) {
        return;
    }
    if (reachedEnd && m_webDavAudioRepeatMode == QStringLiteral("one")) {
        AppLogger::info(QStringLiteral("webdav"), QStringLiteral("Repeating current WebDAV audio item"));
        playWebDavAudioTrack(m_webDavAudioCurrentIndex);
        return;
    }

    auto nextIndex = m_webDavAudioCurrentIndex + 1;
    if (nextIndex >= webDavAudioQueueCount()) {
        if (reachedEnd && m_webDavAudioRepeatMode == QStringLiteral("all")) {
            nextIndex = 0;
            AppLogger::info(QStringLiteral("webdav"), QStringLiteral("Restarting WebDAV audio queue"));
        } else {
            AppLogger::info(QStringLiteral("webdav"), QStringLiteral("WebDAV audio queue completed"));
            clearWebDavAudioPlayback();
            setCurrentView(m_navidrome.active() ? "navidrome" : "webdav");
            return;
        }
    }
    AppLogger::info(QStringLiteral("webdav"),
                    QStringLiteral("Advancing WebDAV audio queue to item %1").arg(nextIndex + 1));
    m_webDavAudioCurrentIndex = nextIndex;
    emit webDavAudioPlaybackChanged();
    playWebDavAudioTrack(nextIndex);
}

void AppViewModel::skipWebDavAudioTrack(int direction)
{
    if (!m_webDavAudioPlaybackActive || webDavAudioQueueCount() <= 1 || direction == 0) {
        return;
    }
    auto nextIndex = m_webDavAudioCurrentIndex + (direction > 0 ? 1 : -1);
    if (nextIndex < 0 || nextIndex >= webDavAudioQueueCount()) {
        if (m_webDavAudioRepeatMode != QStringLiteral("all")) {
            return;
        }
        nextIndex = direction > 0 ? 0 : webDavAudioQueueCount() - 1;
    }
    m_webDavAudioCurrentIndex = nextIndex;
    emit webDavAudioPlaybackChanged();
    playWebDavAudioTrack(nextIndex);
}

void AppViewModel::minimizeWebDavAudioPlayer()
{
    if (!m_webDavAudioPlaybackActive || m_currentView != QStringLiteral("player")) {
        return;
    }
    setCurrentView(m_navidrome.active() ? "navidrome" : "webdav");
    AppLogger::info("player", "Minimized audio player");
}

void AppViewModel::restoreWebDavAudioPlayer()
{
    if (!m_webDavAudioPlaybackActive || m_currentPlaybackUrl.isEmpty()) {
        return;
    }
    setCurrentView(QStringLiteral("player"));
    AppLogger::info(QStringLiteral("webdav"), QStringLiteral("Restored WebDAV audio player"));
}

void AppViewModel::startWebDavAudioQueue(std::vector<WebDavItem> tracks, int startIndex)
{
    if (!m_currentWebDavCard || tracks.empty()) {
        return;
    }
    const auto clampedIndex = std::clamp(startIndex, 0, static_cast<int>(tracks.size()) - 1);
    m_webDavAudioQueue = std::move(tracks);
    m_webDav.audioQueue()->setTracks(m_webDavAudioQueue);
    m_webDavAudioPlaybackActive = true;
    m_webDavAudioCurrentIndex = clampedIndex;
    emit webDavAudioPlaybackChanged();
    playWebDavAudioTrack(clampedIndex);
    if (m_webDavAudioPlaybackActive) setCurrentView(QStringLiteral("player"));
}

void AppViewModel::rebuildWebDavAudioQueue(const std::vector<WebDavItem>& items)
{
    m_webDavAudioQueue.clear();
    m_webDavAudioQueue.reserve(items.size());
    std::ranges::copy_if(items,
                         std::back_inserter(m_webDavAudioQueue),
                         [](const WebDavItem& item) {
        return item.audioPlayable;
    });
    m_webDav.audioQueue()->setTracks(m_webDavAudioQueue);
    if (m_webDavAudioCurrentIndex >= static_cast<int>(m_webDavAudioQueue.size())) {
        m_webDavAudioCurrentIndex = -1;
    }
    emit webDavAudioPlaybackChanged();
}

void AppViewModel::playWebDavAudioTrack(int index)
{
    const bool music = m_navidrome.active();
    if ((!music && !m_currentWebDavCard) || index < 0 || index >= webDavAudioQueueCount()) {
        return;
    }
    finishGlobalPlaybackHistory(m_currentPlaybackPositionSeconds, false);
    finishPlaybackUsageTracking();
    m_currentPlaybackPositionSeconds = 0.0;
    m_currentPlaybackDurationSeconds = 0.0;
    if (!m_webDavPlaybackStreamId.isEmpty()) {
        m_webDavPlaybackProxy.revoke(m_webDavPlaybackStreamId);
        m_webDavPlaybackStreamId.clear();
    }
    MediaItem media;
    QUrl proxyUrl;
    if (music) {
        const auto track = m_navidrome.queue().at(index).toMap();
        media.id = track.value("id").toString();
        media.name = track.value("name").toString();
        media.itemType = "Navidrome";
        media.overview = track.value("artist").toString();
        proxyUrl = m_webDavPlaybackProxy.streamUrlFor(m_navidrome.server(), {}, m_navidrome.streamUrl(index));
        if (proxyUrl.isEmpty()) {
            clearWebDavAudioPlayback();
            setCurrentView("navidrome");
            setError(trText("music.network"));
            return;
        }
        m_navidrome.setPlayingSong(media.id);
        m_webDav.setCurrentPlayingAudioUrl({});
    } else {
        const auto& item = m_webDavAudioQueue[static_cast<size_t>(index)];
        media.id = WebDavItemListModel::canonicalUrlKey(item.url);
        media.name = item.name;
        media.itemType = QStringLiteral("WebDAV Audio");
        media.overview = item.contentType;
        proxyUrl = m_webDavPlaybackProxy.streamUrlFor(m_currentWebDavCard->server, m_webDavPassword, item.url);
        m_webDav.setCurrentPlayingAudioUrl(item.url);
    }
    m_playbackOrigin = music ? PlaybackOrigin::Navidrome : PlaybackOrigin::WebDav;
    m_currentPlaybackUrl = proxyUrl;
    m_currentIptvChannelId.clear();
    m_webDavPlaybackStreamId = proxyUrl.path().section(QLatin1Char('/'), 1, 1);
    m_playbackHttpUsername.clear();
    m_playbackHttpPassword.clear();
    m_playbackAllowInsecureTls = false;
    m_currentMediaSourceId.clear();
    m_currentPlaySessionId.clear();
    m_currentPlaybackStartSeconds = 0.0;
    m_lastPlaybackReportSeconds = -1.0;
    m_playbackStartedReported = false;

    m_selectedItem = std::move(media);
    clearSeriesDetails();
    syncSelectedPeople();
    setForegroundPlaybackActive(true);
    emit selectedItemChanged();
    emit playbackChanged();
    AppLogger::info(music ? "navidrome" : "webdav",
                    QStringLiteral("Playing audio item %1 of %2")
                        .arg(index + 1)
                        .arg(webDavAudioQueueCount()));
}

void AppViewModel::clearWebDavAudioPlayback()
{
    m_webDav.setCurrentPlayingAudioUrl({});
    if (!m_webDavAudioPlaybackActive && m_webDavAudioCurrentIndex < 0) {
        return;
    }
    m_webDavAudioPlaybackActive = false;
    m_webDavAudioCurrentIndex = -1;
    clearCurrentPlayback();
    emit playbackChanged();
    emit webDavAudioPlaybackChanged();
}

void AppViewModel::webDavBack()
{
    if (m_webDav.section() == QStringLiteral("transfers") && !selectedTransferGroupId().isEmpty()) {
        closeTransferGroup();
        return;
    }
    if (m_webDav.goBack()) {
        return;
    }
    if (m_webDavHistory.empty()) {
        backToServices();
        return;
    }
    const auto url = m_webDavHistory.back();
    m_webDavHistory.pop_back();
    loadWebDavDirectory(url);
}

void AppViewModel::refreshWebDavDirectory()
{
    if (!m_webDavCurrentUrl.isEmpty()) {
        loadWebDavDirectory(m_webDavCurrentUrl, true);
    }
}

void AppViewModel::createWebDavFolder(const QString& name)
{
    if (!m_currentWebDavCard || m_currentView != QStringLiteral("webdav") || m_loading ||
        m_webDavUploadPreparing || m_webDavCreatingFolder || m_webDavCurrentUrl.isEmpty()) {
        return;
    }
    clearError();
    const auto folderUrl = WebDavClient::childDirectoryUrl(m_webDavCurrentUrl, name);
    if (!folderUrl) {
        setError(trText(QStringLiteral("webdav.invalidFolderName")));
        return;
    }

    const auto server = m_currentWebDavCard->server;
    const auto parentUrl = m_webDavCurrentUrl;
    const auto generation = ++m_webDavFolderCreationGeneration;
    m_webDavCreatingFolder = true;
    emit webDavCreatingFolderChanged();
    AppLogger::info(QStringLiteral("webdav"), QStringLiteral("Creating a folder in the current WebDAV directory"));
    m_webDavClient.createDirectory(server, m_webDavPassword, *folderUrl,
        [this, serverId = server.id, parentUrl, generation](WebDavVoidResult result) {
            if (generation != m_webDavFolderCreationGeneration) return;
            m_webDavCreatingFolder = false;
            emit webDavCreatingFolderChanged();
            if (!m_currentWebDavCard || m_currentWebDavCard->server.id != serverId ||
                m_currentView != QStringLiteral("webdav") || m_webDavCurrentUrl != parentUrl) {
                return;
            }
            if (!result) {
                AppLogger::warning(QStringLiteral("webdav"),
                                   QStringLiteral("Folder creation failed: %1").arg(displayNetworkError(result.error())));
                setError(result.error().httpStatus == 405 ? trText(QStringLiteral("webdav.folderExists"))
                                                        : displayNetworkError(result.error()));
                return;
            }
            AppLogger::info(QStringLiteral("webdav"), QStringLiteral("Created a WebDAV folder"));
            refreshWebDavDirectory();
        });
}

void AppViewModel::chooseWebDavUploadFiles()
{
    if (!m_currentWebDavCard || m_currentView != QStringLiteral("webdav") || m_webDavUploadPreparing) return;
    m_fileDialogs.openFiles(trText(QStringLiteral("action.upload")), {}, {},
                           [this, serverId = m_currentWebDavCard->server.id, directory = m_webDavCurrentUrl](const QStringList& paths) {
        if (!m_currentWebDavCard || m_currentWebDavCard->server.id != serverId || m_webDavCurrentUrl != directory) return;
        QList<QUrl> files;
        files.reserve(paths.size());
        for (const auto& path : paths) files.append(QUrl::fromLocalFile(path));
        uploadWebDavFiles(files);
    });
}

void AppViewModel::chooseWebDavUploadFolder()
{
    if (!m_currentWebDavCard || m_currentView != QStringLiteral("webdav") || m_webDavUploadPreparing) return;
    m_fileDialogs.selectDirectory(trText(QStringLiteral("action.uploadFolder")), {},
                                 [this, serverId = m_currentWebDavCard->server.id, directory = m_webDavCurrentUrl](const QString& path) {
        if (path.isEmpty() || !m_currentWebDavCard || m_currentWebDavCard->server.id != serverId || m_webDavCurrentUrl != directory) return;
        uploadWebDavFolder(QUrl::fromLocalFile(path));
    });
}

void AppViewModel::uploadWebDavFiles(const QList<QUrl>& files)
{
    if (!m_currentWebDavCard || m_currentView != QStringLiteral("webdav") ||
        m_webDavCurrentUrl.isEmpty() || m_webDavUploadPreparing || files.isEmpty()) {
        return;
    }
    qsizetype uploadCount = 0;
    for (const auto& file : files) {
        if (!file.isLocalFile()) {
            continue;
        }
        const QFileInfo info(file.toLocalFile());
        if (!info.exists() || !info.isFile() || !info.isReadable()) {
            continue;
        }
        enqueueWebDavUploadFile(info.absoluteFilePath(), childWebDavUrl(info.fileName(), false));
        ++uploadCount;
    }
    if (uploadCount > 0) {
        AppLogger::info(QStringLiteral("webdav"),
                        QStringLiteral("Queued %1 selected upload files").arg(uploadCount));
    }
}

void AppViewModel::chooseExternalSubtitle()
{
    if (m_currentView != QStringLiteral("player")) return;
    m_fileDialogs.openFile(trText(QStringLiteral("player.selectSubtitleFile")), {},
                          trText(QStringLiteral("player.subtitleFiles")) +
                              QStringLiteral(" (*.srt *.ass *.ssa *.vtt *.sub *.idx *.sup *.smi *.sami *.lrc *.ttml *.dfxp);;") +
                              trText(QStringLiteral("player.allFiles")) + QStringLiteral(" (*)"),
                          [this, playbackUrl = m_currentPlaybackUrl](const QString& selected) {
        if (m_currentView != QStringLiteral("player")) return;
        if (selected.isEmpty() || playbackUrl != m_currentPlaybackUrl) {
            emit externalSubtitleSelectionCanceled();
            return;
        }
        emit externalSubtitleSelected(QUrl::fromLocalFile(selected));
    });
}

void AppViewModel::chooseLocalMediaFolder()
{
    m_fileDialogs.selectDirectory(trText(QStringLiteral("local.addFolder")), {}, [this](const QString& directory) {
        if (!directory.isEmpty()) addLocalMediaRoot(QUrl::fromLocalFile(directory));
    });
}

void AppViewModel::uploadWebDavFolder(const QUrl& folderUrl)
{
    if (!m_currentWebDavCard || m_currentView != QStringLiteral("webdav") ||
        m_webDavCurrentUrl.isEmpty() || m_webDavUploadPreparing || !folderUrl.isLocalFile()) {
        return;
    }
    const QFileInfo rootInfo(folderUrl.toLocalFile());
    if (!rootInfo.exists() || !rootInfo.isDir() || !rootInfo.isReadable() || rootInfo.fileName().isEmpty()) {
        AppLogger::warning(QStringLiteral("webdav"), QStringLiteral("Rejected an invalid upload folder"));
        return;
    }
    const auto folder = rootInfo.absoluteFilePath();
    const auto rootRemote = childWebDavUrl(rootInfo.fileName(), true);
    const auto server = m_currentWebDavCard->server;
    const auto password = m_webDavPassword;
    const auto generation = ++m_webDavUploadPreparationGeneration;
    const auto cancelFlag = std::make_shared<std::atomic_bool>(false);
    m_webDavUploadScanCanceled = cancelFlag;
    m_webDavUploadPreparing = true;
    emit webDavUploadPreparingChanged();
    AppLogger::info(QStringLiteral("webdav"), QStringLiteral("Preparing a folder upload in the background"));

    using UploadRequests = std::expected<std::vector<TransferManager::TaskRequest>, QString>;
    auto* watcher = new QFutureWatcher<UploadRequests>(this);
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, watcher, generation, server, password, rootInfo, rootRemote]() {
        auto requests = watcher->result();
        watcher->deleteLater();
        // Navigation can clear or replace the service while the filesystem is
        // being scanned. Never read the old optional or enqueue into a new service.
        if (generation != m_webDavUploadPreparationGeneration || !m_currentWebDavCard ||
            m_currentWebDavCard->server.id != server.id) {
            return;
        }
        m_webDavUploadPreparing = false;
        m_webDavUploadScanCanceled.reset();
        emit webDavUploadPreparingChanged();
        if (!requests) {
            setError(requests.error());
            return;
        }
        AppLogger::info(QStringLiteral("webdav"),
                        QStringLiteral("Queued a folder upload with %1 entries").arg(requests->size()));
        m_transferManager.enqueueUploads(server, password, rootInfo.fileName(),
                                         rootRemote.toString(), std::move(*requests));
    });
    // The worker owns only value snapshots; it cannot access the ViewModel or
    // TransferManager after either object has been destroyed.
    watcher->setFuture(QtConcurrent::run([folder, rootRemote, cancelFlag]() {
        return WebDavUploadPlanner::plan(folder, rootRemote, *cancelFlag);
    }));
}

void AppViewModel::downloadWebDavItem(int row)
{
    const auto item = m_webDavItems.itemAt(row);
    if (!item) {
        return;
    }
    downloadWebDavItemObject(*item);
}

void AppViewModel::downloadWebDavItemObject(const WebDavItem& item)
{
    clearError();
    if (!m_currentWebDavCard) {
        return;
    }

    // Snapshot the selected item and service before asynchronous selection;
    // list refreshes cannot change which item this download refers to.
    auto startDownload = [this, item, server = m_currentWebDavCard->server,
                          password = m_webDavPassword](const QString& directory) {
        if (directory.isEmpty()) return;
        const auto targetPath = uniqueLocalPath(directory, item.name);
        const auto available = QStorageInfo(directory).bytesAvailable();
        const auto downloadTitle = item.name;
        const auto directoryDownload = item.directory;
        if (directoryDownload) {
            setLoading(true);
        }

        m_webDavDownloadPlanner.buildPlan(server,
                                          password,
                                          item,
                                          targetPath,
                                          [this, server, password, available, directoryDownload, downloadTitle, targetPath](WebDavDownloadPlanResult result) mutable {
            if (directoryDownload) {
                setLoading(false);
            }
            if (!result) {
                setError(displayNetworkError(result.error()));
                return;
            }

            auto launchDownload = [this, server, password, downloadTitle, targetPath](WebDavDownloadPlan plan) mutable {
                for (const auto& localDirectory : plan.directories) {
                    if (!QDir().mkpath(localDirectory)) {
                        setError(QStringLiteral("Unable to create local download directory"));
                        return;
                    }
                }

                std::vector<TransferManager::TaskRequest> requests;
                requests.reserve(plan.files.size());
                for (auto& file : plan.files) {
                    requests.push_back(TransferManager::TaskRequest {
                        .remoteUrl = std::move(file.remoteUrl),
                        .localPath = std::move(file.localPath),
                        .totalBytes = file.bytesTotal,
                    });
                }
                m_transferManager.enqueueDownloads(server,
                                                   password,
                                                   downloadTitle,
                                                   targetPath,
                                                   std::move(requests));
            };

            auto plan = std::move(*result);
            const auto shouldWarn = !plan.sizeComplete ||
                (available > 0 && plan.bytesTotal > available);
            if (!shouldWarn) {
                launchDownload(std::move(plan));
                return;
            }

            const auto title = trText(QStringLiteral("webdav.spaceWarningTitle"));
            const auto message = !plan.sizeComplete
                ? trText(QStringLiteral("webdav.unknownSizeWarning"))
                : trText(QStringLiteral("webdav.spaceWarning")).arg(sizeText(plan.bytesTotal), sizeText(available));
            m_pendingDownloadWarningReply = [launchDownload, plan = std::move(plan)](bool accepted) mutable {
                if (accepted) {
                    launchDownload(std::move(plan));
                }
            };
            emit downloadSpaceWarningRequested(title, message);
        });
    };
    if (m_defaultDownloadDirectory.isEmpty()) {
        m_fileDialogs.selectDirectory(trText(QStringLiteral("webdav.defaultDownload")), {}, std::move(startDownload));
    } else {
        startDownload(m_defaultDownloadDirectory);
    }
}

void AppViewModel::restoreTssl()
{
    clearError();
    setWebDavTsslStatus({});
    m_fileDialogs.openFile(trText(QStringLiteral("webdav.tsslRestore")),
                          {},
                          QStringLiteral("TSSL key packages (*.tssl)"),
                          [this](const QString& selected) {
        if (selected.isEmpty()) {
            return;
        }
        const auto restored = m_tsslStore.restoreFromFile(selected);
        if (!restored) {
            if (restored.error() == TsslStore::packageAlreadyExistsError()) {
                const auto message = trText(QStringLiteral("webdav.tsslAlreadyExists"));
                setWebDavTsslStatus(message);
                emit tsslOperationNoticeRequested(message, true);
                return;
            }
            setError(restored.error());
            return;
        }
        AppLogger::info(QStringLiteral("encrypted-hls"),
                        QStringLiteral("Restored a local TSSL key package"));
        refreshTsslPackages();
        const auto message = trText(QStringLiteral("webdav.tsslRestored"));
        setWebDavTsslStatus(message);
        emit tsslOperationNoticeRequested(message, false);
    });
}

void AppViewModel::exportWebDavTssl(int row)
{
    const auto item = m_webDavItems.itemAt(row);
    if (!item) {
        return;
    }
    exportWebDavTsslItem(*item);
}

void AppViewModel::exportWebDavTsslItem(const WebDavItem& item)
{
    clearError();
    setWebDavTsslStatus({});
    if (!item.encryptedHls || !m_currentWebDavCard) {
        return;
    }

    const auto serverId = m_currentWebDavCard->server.id;
    setLoading(true);
    m_encryptedHlsPlaybackProxy.resolveRootDigest(
        m_currentWebDavCard->server,
        m_webDavPassword,
        item.url,
        [this, serverId, itemName = item.name](EncryptedHlsDigestResult result) {
            setLoading(false);
            if (m_currentView != QStringLiteral("webdav") || !m_currentWebDavCard || m_currentWebDavCard->server.id != serverId) {
                return;
            }
            if (!result) {
                setError(result.error());
                return;
            }

            auto exportDirectory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
            auto exportName = QFileInfo(itemName).completeBaseName() + QStringLiteral(".tssl");
            m_fileDialogs.saveFile(trText(QStringLiteral("webdav.tsslExport")),
                                   QDir(exportDirectory).filePath(exportName),
                                   QStringLiteral("TSSL key packages (*.tssl)"), QStringLiteral("tssl"),
                                   [this, digest = *result](const QString& destination) {
                if (destination.isEmpty()) {
                    return;
                }
                if (auto exported = m_tsslStore.exportByRootDigest(digest, destination); !exported) {
                    setError(exported.error());
                    return;
                }
                AppLogger::info(QStringLiteral("encrypted-hls"),
                                QStringLiteral("Exported a local TSSL key package"));
                const auto message = trText(QStringLiteral("webdav.tsslExported"));
                setWebDavTsslStatus(message);
                emit tsslOperationNoticeRequested(message, false);
            });
        });
}

void AppViewModel::openEncryptedHlsRestore()
{
    clearError();
    setCurrentView(QStringLiteral("encryptedHlsRestore"));
}

void AppViewModel::openM3u8sManager()
{
    clearError();
    // A package refresh can synchronously create a large Repeater model on the
    // GUI thread when its worker result is applied.  Invalidate older visits
    // and apply this visit after the card transition has settled.
    const auto refreshGeneration = ++m_tsslRefreshGeneration;
    setCurrentView(QStringLiteral("m3u8sManager"));
    const auto refreshDelay = pageTransitionsEnabled() ? builtInServiceRefreshDelayMs : 0;
    QTimer::singleShot(refreshDelay, this, [this, refreshGeneration]() {
        if (m_currentView == QStringLiteral("m3u8sManager")
            && refreshGeneration == m_tsslRefreshGeneration) {
            refreshTsslPackages();
        }
    });
}

void AppViewModel::refreshTsslPackages()
{
    m_encryptedHlsPlaybackProxy.invalidatePreviewCache();
    const auto generation = ++m_tsslRefreshGeneration;
    // Any page still being parsed belongs to the previous listing.
    ++m_tsslPageRequestGeneration;
    m_tsslLoadedPackageCount = 0;
    m_tsslPackagesLoading = true;
    m_tsslPackagesHasMore = false;
    emit tsslPackagesStateChanged();

    const auto store = m_tsslStore;
    auto* watcher = new QFutureWatcher<std::expected<std::vector<TsslPackageSummary>, QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation]() mutable {
        auto summaries = watcher->future().takeResult();
        watcher->deleteLater();
        if (generation != m_tsslRefreshGeneration) {
            return;
        }
        if (!summaries) {
            m_tsslPackagesLoading = false;
            emit tsslPackagesStateChanged();
            AppLogger::warning(QStringLiteral("tssl"),
                               QStringLiteral("List package catalogue failed: %1").arg(summaries.error()));
            setError(summaries.error());
            return;
        }
        // Loading stays true across this call so a date filter the new catalogue
        // invalidates does not trigger a page load of its own.
        m_tsslPackages.setSummaries(std::move(*summaries));
        m_tsslPackagesLoading = false;
        loadTsslPackagePage(true);
    });
    watcher->setFuture(QtConcurrent::run([store]() mutable {
        return store.listPackageSummaries();
    }));
}

void AppViewModel::loadMoreTsslPackages()
{
    loadTsslPackagePage(false);
}

void AppViewModel::loadTsslPackagePage(bool resetItems)
{
    if (m_tsslPackagesLoading) {
        return;
    }
    const auto paths = m_tsslPackages.filteredSummaryPaths();
    const auto totalVisible = static_cast<int>(paths.size());
    if (resetItems) {
        m_tsslPackages.setPackages({});
        m_tsslLoadedPackageCount = 0;
    }
    const auto startIndex = std::min(m_tsslLoadedPackageCount, totalVisible);
    auto pagePaths = paths.mid(startIndex, m_tsslPageSize);
    if (pagePaths.isEmpty()) {
        m_tsslPackagesHasMore = false;
        emit tsslPackagesStateChanged();
        return;
    }

    const auto requestedCount = static_cast<int>(pagePaths.size());
    m_tsslPackagesLoading = true;
    m_tsslPackagesHasMore = startIndex + requestedCount < totalVisible;
    emit tsslPackagesStateChanged();

    const auto generation = ++m_tsslPageRequestGeneration;
    const auto store = m_tsslStore;
    auto* watcher = new QFutureWatcher<std::expected<std::vector<TsslPackageInfo>, QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, watcher, generation, resetItems, requestedCount]() mutable {
                auto packages = watcher->future().takeResult();
                watcher->deleteLater();
                if (generation != m_tsslPageRequestGeneration) {
                    return;
                }
                m_tsslPackagesLoading = false;
                if (!packages) {
                    m_tsslPackagesHasMore = false;
                    AppLogger::warning(QStringLiteral("tssl"),
                                       QStringLiteral("Parse package page failed: %1").arg(packages.error()));
                    setError(packages.error());
                    emit tsslPackagesStateChanged();
                    return;
                }
                const auto loadedCount = static_cast<int>(packages->size());
                if (resetItems) {
                    m_tsslPackages.setPackages(std::move(*packages));
                } else {
                    m_tsslPackages.appendPackages(std::move(*packages));
                }
                m_tsslLoadedPackageCount += loadedCount;
                if (loadedCount < requestedCount) {
                    // The store skipped files it could not list; do not chase a page that
                    // will never arrive.
                    m_tsslPackagesHasMore = false;
                }
                emit tsslPackagesStateChanged();
            });
    watcher->setFuture(QtConcurrent::run([store, pagePaths]() mutable {
        return store.packageInfosForPaths(pagePaths);
    }));
}

void AppViewModel::refreshTsslBatchPackages()
{
    const auto generation = ++m_tsslBatchRefreshGeneration;
    const auto store = m_tsslStore;
    auto* watcher = new QFutureWatcher<std::expected<std::vector<TsslPackageInfo>, QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation]() mutable {
        auto packages = watcher->future().takeResult();
        watcher->deleteLater();
        if (generation != m_tsslBatchRefreshGeneration) {
            return;
        }
        if (!packages) {
            setError(packages.error());
            return;
        }
        m_tsslBatchPackages.setPackages(std::move(*packages));
    });
    watcher->setFuture(QtConcurrent::run([store]() mutable {
        return store.listPackages();
    }));
}

void AppViewModel::restoreManagedTssl()
{
    clearError();
    m_fileDialogs.openFile(trText(QStringLiteral("m3u8s.importTssl")),
                          QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                          QStringLiteral("TSSL key packages (*.tssl)"),
                          [this](const QString& selected) {
        if (selected.isEmpty()) {
            return;
        }
        const auto restored = m_tsslStore.restoreFromFile(selected);
        if (!restored) {
            if (restored.error() == TsslStore::packageAlreadyExistsError()) {
                const auto message = trText(QStringLiteral("m3u8s.tsslAlreadyExists"));
                m_m3u8sStatus = message;
                emit m3u8sStatusChanged();
                emit tsslOperationNoticeRequested(message, true);
                return;
            }
            setError(restored.error());
            return;
        }
        refreshTsslPackages();
        m_m3u8sStatus = trText(QStringLiteral("m3u8s.restoredStatus"));
        emit m3u8sStatusChanged();
        emit tsslOperationNoticeRequested(m_m3u8sStatus, false);
        AppLogger::info(QStringLiteral("encrypted-hls"), QStringLiteral("Imported a managed TSSL package"));
    });
}

void AppViewModel::exportManagedTssl(int row)
{
    clearError();
    const auto package = m_tsslPackages.packageAt(row);
    if (!package) {
        setError(trText(QStringLiteral("m3u8s.invalidPackage")));
        return;
    }
    const auto suggestedName = QString::fromLatin1(package->rootManifestDigest.toHex().first(16)) +
        QStringLiteral(".tssl");
    m_fileDialogs.saveFile(trText(QStringLiteral("m3u8s.exportTssl")),
                          QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(suggestedName),
                          QStringLiteral("TSSL key packages (*.tssl)"), QStringLiteral("tssl"),
                          [this, digest = package->rootManifestDigest](const QString& destination) {
        if (destination.isEmpty()) {
            return;
        }
        if (auto exported = m_tsslStore.exportByRootDigest(digest, destination); !exported) {
            setError(exported.error());
            return;
        }
        m_m3u8sStatus = trText(QStringLiteral("m3u8s.exportedStatus"));
        emit m3u8sStatusChanged();
        emit tsslOperationNoticeRequested(m_m3u8sStatus, false);
        AppLogger::info(QStringLiteral("encrypted-hls"), QStringLiteral("Exported a managed TSSL package"));
    });
}

void AppViewModel::setTsslBackupS3Secret(const QString& secret)
{
    clearError();
    const auto normalized = secret.trimmed();
    std::expected<void, QString> result = normalized.isEmpty()
        ? CredentialStore::deleteSecret(QStringLiteral("tsslBackupS3Secret"))
        : CredentialStore::saveSecret(QStringLiteral("tsslBackupS3Secret"), normalized);
    if (!result) {
        setError(result.error());
        return;
    }
    m_tsslBackupS3SecretConfigured = !normalized.isEmpty();
    emit tsslBackupChanged();
}

void AppViewModel::chooseTsslBackupLocalPath()
{
    clearError();
    const auto initialDirectory = m_tsslBackupLocalPath.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
        : m_tsslBackupLocalPath;
    m_fileDialogs.selectDirectory(trText(QStringLiteral("tsslBackup.choosePath")),
                          initialDirectory,
                          [this](const QString& directory) {
        if (!directory.isEmpty()) {
            setTsslBackupLocalPath(directory);
        }
    });
}

void AppViewModel::backupTsslToConfiguredTarget()
{
    clearError();
    if (m_tsslBackupRunning) return;

    const auto localBackup = m_tsslBackupTarget == QStringLiteral("local");
    TsslBackupTarget target;
    if (localBackup) {
        if (m_tsslBackupLocalPath.trimmed().isEmpty()) {
            setError(trText(QStringLiteral("tsslBackup.noLocalPath")));
            return;
        }
    } else if (m_tsslBackupTarget == QStringLiteral("webdav")) {
        std::optional<ServiceCard> selected;
        for (int row = 0; row < m_services.count(); ++row) {
            const auto card = m_services.cardAt(row);
            if (card && card->server.serviceType == ServiceType::WebDAV &&
                card->server.id == m_tsslBackupWebDavServiceId) {
                selected = card;
                break;
            }
        }
        if (!selected) {
            setError(trText(QStringLiteral("tsslBackup.noWebDavService")));
            return;
        }
        target.type = TsslBackupTarget::Type::WebDav;
        target.webDavServer = selected->server;
        target.webDavPath = m_tsslBackupWebDavPath;
    } else if (m_tsslBackupTarget == QStringLiteral("s3")) {
        target.type = TsslBackupTarget::Type::S3;
        target.s3Endpoint = QUrl(m_tsslBackupS3Endpoint.trimmed());
        target.s3Bucket = m_tsslBackupS3Bucket.trimmed();
        target.s3Region = m_tsslBackupS3Region.trimmed();
        target.s3Prefix = m_tsslBackupS3Prefix.trimmed();
        target.s3AccessKey = m_tsslBackupS3AccessKey.trimmed();
    } else {
        setError(trText(QStringLiteral("tsslBackup.noTarget")));
        return;
    }

    // Snapshot the target before preparing files; editing Settings while the
    // scan runs must not redirect the pending backup to a different location.
    target.format = m_tsslBackupFormat == QStringLiteral("files")
        ? TsslBackupTarget::Format::Files : TsslBackupTarget::Format::Zip;
    const auto cancellation = std::make_shared<std::atomic_bool>(false);
    m_tsslBackupCancellation = cancellation;
    m_tsslBackupRunning = true;
    m_tsslBackupCancelable = true;
    m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusScanning"));
    emit tsslBackupChanged();

    const auto fail = [this, cancellation](const QString& error) {
        m_tsslBackupRunning = false;
        m_tsslBackupCancelable = false;
        m_tsslBackupCancellation.reset();
        const auto canceled = cancellation->load();
        m_tsslBackupStatus = trText(canceled ? QStringLiteral("tsslBackup.statusCanceled")
                                            : QStringLiteral("tsslBackup.statusFailed"));
        emit tsslBackupChanged();
        if (!canceled) setError(error);
    };
    if (localBackup) {
        auto* watcher = new QFutureWatcher<TsslBackupResult>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, fail, cancellation]() {
            const auto result = watcher->future().takeResult();
            watcher->deleteLater();
            if (!result || cancellation->load()) {
                fail(result ? QString() : result.error());
                return;
            }
            m_tsslBackupRunning = false;
            m_tsslBackupCancelable = false;
            m_tsslBackupCancellation.reset();
            m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusLocalDone")).arg(*result);
            emit tsslBackupChanged();
            emit tsslOperationNoticeRequested(m_tsslBackupStatus, false);
            AppLogger::info(QStringLiteral("encrypted-hls"),
                            QStringLiteral("Backed up %1 managed TSSL packages to a local folder").arg(*result));
        });
        watcher->setFuture(TsslBackupService::backupLocal(m_tsslStore, m_tsslBackupLocalPath,
            target.format, cancellation.get(), tsslBackupProgressCallback(cancellation)));
        return;
    }

    auto* watcher = new QFutureWatcher<TsslBackupPackagesResult>(this);
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, watcher, fail, cancellation,
             target = std::move(target)]() mutable {
        auto prepared = watcher->future().takeResult();
        watcher->deleteLater();
        if (cancellation->load()) { fail({}); return; }
        if (!prepared || prepared->files.isEmpty()) {
            fail(prepared ? trText(QStringLiteral("tsslBackup.noPackages")) : prepared.error());
            return;
        }

        if (target.type == TsslBackupTarget::Type::WebDav) {
            const auto password = loadWebDavPassword(target.webDavServer);
            if (!password) {
                fail(trText(QStringLiteral("tsslBackup.webDavPasswordRequired")));
                return;
            }
            target.webDavPassword = *password;
        } else {
            const auto secret = CredentialStore::loadSecret(QStringLiteral("tsslBackupS3Secret"));
            if (!secret || !*secret || (*secret)->isEmpty()) {
                fail(secret ? trText(QStringLiteral("tsslBackup.s3SecretRequired")) : secret.error());
                return;
            }
            target.s3SecretKey = **secret;
        }
        m_tsslBackupCancelable = true;
        m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusPreparing")).arg(prepared->files.size());
        emit tsslBackupChanged();
        m_tsslBackupService.backup(target, std::move(prepared->files), [this, fail, cancellation](TsslBackupResult result) {
            if (!result || cancellation->load()) {
                fail(result ? QString() : result.error());
                return;
            }
            m_tsslBackupRunning = false;
            m_tsslBackupCancelable = false;
            m_tsslBackupCancellation.reset();
            m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusDone")).arg(*result);
            emit tsslBackupChanged();
            emit tsslOperationNoticeRequested(m_tsslBackupStatus, false);
            AppLogger::info(QStringLiteral("encrypted-hls"),
                            QStringLiteral("Backed up %1 managed TSSL packages to a remote target").arg(*result));
        });
    });
    watcher->setFuture(TsslBackupService::preparePackages(m_tsslStore));
}

void AppViewModel::updateTsslBackupProgress(const QString& stage, int completed, int total)
{
    if (!m_tsslBackupRunning || (m_tsslBackupCancellation && m_tsslBackupCancellation->load())) return;
    QString key;
    if (stage == QStringLiteral("compressing")) key = QStringLiteral("tsslBackup.statusCompressing");
    else if (stage == QStringLiteral("copying")) key = QStringLiteral("tsslBackup.statusCopyProgress");
    else if (stage == QStringLiteral("uploading")) key = QStringLiteral("tsslBackup.statusProgress");
    else if (stage == QStringLiteral("downloading")) key = QStringLiteral("tsslBackup.statusDownloading");
    else if (stage == QStringLiteral("extracting")) key = QStringLiteral("tsslBackup.statusExtracting");
    else if (stage == QStringLiteral("importing")) key = QStringLiteral("tsslBackup.statusImporting");
    else if (stage == QStringLiteral("preparing")) key = QStringLiteral("tsslBackup.statusPreparing");
    else key = QStringLiteral("tsslBackup.statusScanning");
    m_tsslBackupStatus = trText(key);
    if (m_tsslBackupStatus.contains(QStringLiteral("%2")))
        m_tsslBackupStatus = m_tsslBackupStatus.arg(completed).arg(total);
    else if (m_tsslBackupStatus.contains(QStringLiteral("%1")))
        m_tsslBackupStatus = m_tsslBackupStatus.arg(total);
    emit tsslBackupChanged();
}

std::function<void(const QString&, int, int)> AppViewModel::tsslBackupProgressCallback(
    const std::shared_ptr<std::atomic_bool>& cancellation)
{
    struct ProgressState final {
        QString stage;
        std::chrono::steady_clock::time_point lastUpdate;
    };
    const auto progressState = std::make_shared<ProgressState>();
    const QPointer<AppViewModel> owner(this);
    return [owner, cancellation, progressState](const QString& stage, int completed, int total) {
        if (!owner || cancellation->load()) return;
        // A worker can finish many small packages in one second. Keep progress
        // responsive without filling the GUI event queue with one event per file.
        const auto now = std::chrono::steady_clock::now();
        if (stage == progressState->stage && completed < total
            && now - progressState->lastUpdate < std::chrono::milliseconds(100)) return;
        progressState->stage = stage;
        progressState->lastUpdate = now;
        QMetaObject::invokeMethod(owner.data(), [owner, cancellation, stage, completed, total] {
            if (owner && owner->m_tsslBackupCancellation == cancellation)
                owner->updateTsslBackupProgress(stage, completed, total);
        }, Qt::QueuedConnection);
    };
}

void AppViewModel::restoreTsslBackupFiles(QStringList sourcePaths)
{
    if (sourcePaths.isEmpty()) {
        m_tsslBackupService.cleanupRestoreFiles();
        m_tsslBackupRunning = false;
        m_tsslBackupCancelable = false;
        m_tsslBackupCancellation.reset();
        m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusFailed"));
        emit tsslBackupChanged();
        setError(trText(QStringLiteral("tsslBackup.noBackupFiles")));
        return;
    }
    if (!m_tsslBackupCancellation) m_tsslBackupCancellation = std::make_shared<std::atomic_bool>(false);
    const auto cancellation = m_tsslBackupCancellation;
    m_tsslBackupRunning = true;
    m_tsslBackupCancelable = true;
    m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusRestoring")).arg(sourcePaths.size());
    emit tsslBackupChanged();

    auto* watcher = new QFutureWatcher<TsslRestoreSummary>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher]() {
        const auto summary = watcher->future().takeResult();
        watcher->deleteLater();
        m_tsslBackupService.cleanupRestoreFiles();
        m_tsslBackupRunning = false;
        m_tsslBackupCancelable = false;
        m_tsslBackupCancellation.reset();
        m_tsslBackupStatus = summary.canceled
            ? trText(QStringLiteral("tsslBackup.statusRestoreCanceled"))
            : trText(QStringLiteral("tsslBackup.statusRestoreDone"))
                .arg(summary.restored).arg(summary.alreadyExists).arg(summary.failed);
        emit tsslBackupChanged();

        const auto hasWarnings = summary.canceled || summary.alreadyExists > 0 || summary.failed > 0;
        emit tsslOperationNoticeRequested(m_tsslBackupStatus, hasWarnings);
        if (!summary.canceled && summary.failed > 0 && !summary.firstError.isEmpty()) {
            setError(summary.firstError);
        }
        if (summary.restored > 0) {
            refreshTsslPackages();
        }
        AppLogger::info(QStringLiteral("encrypted-hls"),
                        QStringLiteral("Restored %1 managed TSSL packages from a backup target")
                            .arg(summary.restored));
    });
    watcher->setFuture(QtConcurrent::run(
        [store = m_tsslStore, sourcePaths = std::move(sourcePaths), cancellation,
         stageProgress = tsslBackupProgressCallback(cancellation),
         restoreLease = m_tsslBackupService.restoreFilesLease()]() mutable {
            return TsslImportWorkflow::run(store, sourcePaths, cancellation.get(), {}, stageProgress);
        }));
}

void AppViewModel::restoreTsslBackup()
{
    clearError();
    if (m_tsslBackupRunning) return;

    if (m_tsslBackupTarget == QStringLiteral("local")) {
        if (m_tsslBackupLocalPath.trimmed().isEmpty()) {
            setError(trText(QStringLiteral("tsslBackup.noLocalPath")));
            return;
        }
        const auto cancellation = std::make_shared<std::atomic_bool>(false);
        m_tsslBackupCancellation = cancellation;
        m_tsslBackupRunning = true;
        m_tsslBackupCancelable = true;
        m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusLocalPreparing"));
        emit tsslBackupChanged();
        auto* watcher = new QFutureWatcher<TsslBackupRestoreResult>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, cancellation] {
            auto result = watcher->future().takeResult();
            watcher->deleteLater();
            if (!result || cancellation->load()) {
                m_tsslBackupRunning = false;
                m_tsslBackupCancelable = false;
                m_tsslBackupCancellation.reset();
                m_tsslBackupStatus = trText(cancellation->load()
                    ? QStringLiteral("tsslBackup.statusRestoreCanceled")
                    : QStringLiteral("tsslBackup.statusFailed"));
                emit tsslBackupChanged();
                if (!cancellation->load()) setError(result.error());
                return;
            }
            restoreTsslBackupFiles(std::move(*result));
        });
        watcher->setFuture(QtConcurrent::run(
            [directory = m_tsslBackupLocalPath, cancellation,
             invalidPath = trText(QStringLiteral("tsslBackup.invalidLocalPath"))]() -> TsslBackupRestoreResult {
                if (cancellation->load()) return QStringList();
                const QFileInfo directoryInfo(directory);
                if (!directoryInfo.exists() || !directoryInfo.isDir() || !directoryInfo.isReadable())
                    return std::unexpected(invalidPath);
                return TsslBackupArchive::discover(directoryInfo.absoluteFilePath());
            }));
        return;
    }

    TsslBackupTarget target;
    if (m_tsslBackupTarget == QStringLiteral("webdav")) {
        std::optional<ServiceCard> selected;
        for (int row = 0; row < m_services.count(); ++row) {
            const auto card = m_services.cardAt(row);
            if (card && card->server.serviceType == ServiceType::WebDAV &&
                card->server.id == m_tsslBackupWebDavServiceId) {
                selected = card;
                break;
            }
        }
        if (!selected) {
            setError(trText(QStringLiteral("tsslBackup.noWebDavService")));
            return;
        }
        const auto password = loadWebDavPassword(selected->server);
        if (!password) {
            setError(trText(QStringLiteral("tsslBackup.webDavPasswordRequired")));
            return;
        }
        target.type = TsslBackupTarget::Type::WebDav;
        target.webDavServer = selected->server;
        target.webDavPassword = *password;
        target.webDavPath = m_tsslBackupWebDavPath;
    } else if (m_tsslBackupTarget == QStringLiteral("s3")) {
        const auto secret = CredentialStore::loadSecret(QStringLiteral("tsslBackupS3Secret"));
        if (!secret || !*secret || (*secret)->isEmpty()) {
            setError(secret ? trText(QStringLiteral("tsslBackup.s3SecretRequired")) : secret.error());
            return;
        }
        target.type = TsslBackupTarget::Type::S3;
        target.s3Endpoint = QUrl(m_tsslBackupS3Endpoint.trimmed());
        target.s3Bucket = m_tsslBackupS3Bucket.trimmed();
        target.s3Region = m_tsslBackupS3Region.trimmed();
        target.s3Prefix = m_tsslBackupS3Prefix.trimmed();
        target.s3AccessKey = m_tsslBackupS3AccessKey.trimmed();
        target.s3SecretKey = **secret;
    } else {
        setError(trText(QStringLiteral("tsslBackup.noTarget")));
        return;
    }

    m_tsslBackupRunning = true;
    m_tsslBackupCancelable = true;
    m_tsslBackupCancellation = std::make_shared<std::atomic_bool>(false);
    m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusRemotePreparing"));
    emit tsslBackupChanged();
    // A synchronous observer can cancel during the initial status signal,
    // before the remote service has started and can receive cancel().
    if (m_tsslBackupCancellation->load()) {
        m_tsslBackupRunning = false;
        m_tsslBackupCancelable = false;
        m_tsslBackupCancellation.reset();
        m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusRestoreCanceled"));
        emit tsslBackupChanged();
        return;
    }
    AppLogger::info(QStringLiteral("tssl-backup"), QStringLiteral("Listing remote TSSL backups"));
    m_tsslBackupService.restore(target, [this](TsslBackupRestoreResult result) {
        m_tsslBackupCancelable = false;
        if (!result) {
            m_tsslBackupRunning = false;
            m_tsslBackupService.cleanupRestoreFiles();
            const auto canceled = m_tsslBackupCancellation && m_tsslBackupCancellation->load();
            m_tsslBackupCancellation.reset();
            if (canceled || result.error() == QStringLiteral("TSSL restore canceled")) {
                AppLogger::info(QStringLiteral("tssl-backup"), QStringLiteral("Remote TSSL restore canceled"));
                m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusRestoreCanceled"));
                emit tsslBackupChanged();
                return;
            }
            m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusFailed"));
            emit tsslBackupChanged();
            AppLogger::warning(QStringLiteral("tssl-backup"), ErrorPresentation::sanitizeDetails(result.error()));
            setError(result.error());
            return;
        }
        if (result->isEmpty()) {
            m_tsslBackupRunning = false;
            m_tsslBackupService.cleanupRestoreFiles();
            m_tsslBackupCancellation.reset();
            m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusFailed"));
            emit tsslBackupChanged();
            setError(trText(QStringLiteral("tsslBackup.noRemoteFiles")));
            return;
        }
        restoreTsslBackupFiles(std::move(*result));
    });
}

void AppViewModel::cancelTsslBackup()
{
    if (!m_tsslBackupRunning || !m_tsslBackupCancelable) return;
    if (m_tsslBackupCancellation) m_tsslBackupCancellation->store(true);
    m_tsslBackupCancelable = false;
    m_tsslBackupStatus = trText(QStringLiteral("tsslBackup.statusCanceling"));
    emit tsslBackupChanged();
    m_tsslBackupService.cancel();
}

void AppViewModel::exportManagedTsslBatch(const QVariantList& rows)
{
    clearError();
    if (m_m3u8sBatchExporting) {
        return;
    }

    std::vector<QByteArray> digests;
    digests.reserve(static_cast<size_t>(rows.size()));
    for (const auto& value : rows) {
        bool converted = false;
        const auto row = value.toInt(&converted);
        const auto package = converted ? m_tsslBatchPackages.packageAt(row) : std::nullopt;
        if (!package) {
            setError(trText(QStringLiteral("m3u8s.invalidPackage")));
            return;
        }
        if (package->valid
            && std::ranges::find(digests, package->rootManifestDigest) == digests.end()) {
            digests.push_back(package->rootManifestDigest);
        }
    }
    if (digests.empty()) {
        setError(trText(QStringLiteral("m3u8s.batchExportEmpty")));
        return;
    }

    m_fileDialogs.selectDirectory(trText(QStringLiteral("m3u8s.batchExportDestination")),
                          QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                          [this, digests = std::move(digests)](const QString& destination) mutable {
        if (m_m3u8sBatchExporting) return;
        if (destination.isEmpty()) {
            return;
        }

        m_m3u8sBatchExporting = true;
        m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchExportingStatus")).arg(digests.size());
        emit m3u8sStatusChanged();

        using ExportResult = std::expected<int, QString>;
        auto* watcher = new QFutureWatcher<ExportResult>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher]() {
            const auto result = watcher->result();
            watcher->deleteLater();
            m_m3u8sBatchExporting = false;
            if (!result) {
                m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchExportFailedStatus"));
                emit m3u8sStatusChanged();
                setError(result.error());
                return;
            }
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchExportedStatus")).arg(*result);
            emit m3u8sStatusChanged();
            emit tsslOperationNoticeRequested(m_m3u8sStatus, false);
            AppLogger::info(QStringLiteral("encrypted-hls"),
                            QStringLiteral("Exported %1 managed TSSL packages").arg(*result));
        });
        watcher->setFuture(QtConcurrent::run(
            [store = m_tsslStore, digests = std::move(digests), destination]() {
                return store.exportByRootDigests(digests, destination);
            }));
    });
}

void AppViewModel::deleteManagedTssl(const QString& rootDigest)
{
    clearError();
    const auto digest = QByteArray::fromHex(rootDigest.trimmed().toLatin1());
    if (digest.size() != 32) {
        setError(trText(QStringLiteral("m3u8s.invalidPackage")));
        return;
    }
    if (auto deleted = m_tsslStore.deleteByRootDigest(digest); !deleted) {
        setError(deleted.error());
        return;
    }
    refreshTsslPackages();
    m_m3u8sStatus = trText(QStringLiteral("m3u8s.deletedStatus"));
    emit m3u8sStatusChanged();
    AppLogger::info(QStringLiteral("encrypted-hls"), QStringLiteral("Deleted a managed TSSL package"));
}

void AppViewModel::addM3u8sVideoSource(const QUrl& file)
{
    clearError();
    if (m3u8sPackaging()) {
        return;
    }
    if (!file.isLocalFile()) {
        AppLogger::warning(QStringLiteral("encrypted-hls"),
                           QStringLiteral("Rejected a selected video because the file dialog did not return a local URL"));
        setError(trText(QStringLiteral("m3u8s.invalidVideo")));
        return;
    }
    const QFileInfo sourceInfo(file.toLocalFile());
    if (!sourceInfo.exists() || !sourceInfo.isFile() || !sourceInfo.isReadable()) {
        AppLogger::warning(QStringLiteral("encrypted-hls"),
                           QStringLiteral("Rejected selected video '%1' because it is unavailable or unreadable")
                               .arg(sourceInfo.fileName()));
        setError(trText(QStringLiteral("m3u8s.invalidVideo")));
        return;
    }
    if (!EncryptedHlsSourcePlanner::isSupportedVideoFile(sourceInfo.fileName())) {
        AppLogger::warning(QStringLiteral("encrypted-hls"),
                           QStringLiteral("Rejected selected video '%1' because its extension is unsupported")
                               .arg(sourceInfo.fileName()));
        setError(trText(QStringLiteral("m3u8s.invalidVideo")));
        return;
    }
    const auto sourcePath = QDir::cleanPath(sourceInfo.absoluteFilePath());
    const auto duplicate = std::ranges::any_of(m_m3u8sSelectedSources, [&sourcePath](const QString& existing) {
        return existing.compare(sourcePath,
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
                                Qt::CaseInsensitive
#else
                                Qt::CaseSensitive
#endif
                                ) == 0;
    });
    if (!duplicate) {
        m_m3u8sSelectedSources.append(sourcePath);
        emit m3u8sSourceSelectionChanged();
    }
}

void AppViewModel::deleteManagedTsslBatch(const QVariantList& rows)
{
    clearError();
    if (m_m3u8sBatchExporting) {
        return;
    }

    std::vector<QByteArray> digests;
    digests.reserve(static_cast<size_t>(rows.size()));
    for (const auto& value : rows) {
        bool converted = false;
        const auto row = value.toInt(&converted);
        const auto package = converted ? m_tsslBatchPackages.packageAt(row) : std::nullopt;
        if (!package) {
            setError(trText(QStringLiteral("m3u8s.invalidPackage")));
            return;
        }
        if (std::ranges::find(digests, package->rootManifestDigest) == digests.end()) {
            digests.push_back(package->rootManifestDigest);
        }
    }
    if (digests.empty()) {
        setError(trText(QStringLiteral("m3u8s.batchDeleteEmpty")));
        return;
    }

    m_m3u8sBatchExporting = true;
    m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchDeletingStatus")).arg(digests.size());
    emit m3u8sStatusChanged();

    using DeleteResult = std::expected<int, QString>;
    auto* watcher = new QFutureWatcher<DeleteResult>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher]() {
        const auto result = watcher->result();
        watcher->deleteLater();
        m_m3u8sBatchExporting = false;
        refreshTsslPackages();
        // The batch dialog stays open across a batch delete and reads its own model,
        // which is no longer covered by the manager refresh.
        refreshTsslBatchPackages();
        if (!result) {
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchDeleteFailedStatus"));
            emit m3u8sStatusChanged();
            setError(result.error());
            return;
        }
        m_m3u8sStatus = trText(QStringLiteral("m3u8s.batchDeletedStatus")).arg(*result);
        emit m3u8sStatusChanged();
        AppLogger::info(QStringLiteral("encrypted-hls"),
                        QStringLiteral("Deleted %1 managed TSSL packages").arg(*result));
    });
    watcher->setFuture(QtConcurrent::run(
        [store = m_tsslStore, digests = std::move(digests)]() -> DeleteResult {
            int deletedCount = 0;
            for (const auto& digest : digests) {
                if (auto deleted = store.deleteByRootDigest(digest); !deleted) {
                    return std::unexpected(QStringLiteral("Deleted %1 TSSL packages before an error occurred: %2")
                                               .arg(deletedCount)
                                               .arg(deleted.error()));
                }
                ++deletedCount;
            }
            return deletedCount;
        }));
}

void AppViewModel::chooseM3u8sFolderSources()
{
    clearError();
    if (m3u8sPackaging()) {
        return;
    }

    auto initialDirectory = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (initialDirectory.isEmpty()) {
        initialDirectory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    }
    if (!m_m3u8sSelectedSources.isEmpty()) {
        const QFileInfo lastSource(m_m3u8sSelectedSources.constLast());
        initialDirectory = lastSource.isDir() ? lastSource.absoluteFilePath()
                                              : lastSource.absolutePath();
    }

    m_fileDialogs.selectDirectories(trText(QStringLiteral("m3u8s.chooseFolders")), initialDirectory,
                                   [this](const QStringList& selectedFolders) {
        for (const auto& folder : selectedFolders) {
            addM3u8sFolderSource(QUrl::fromLocalFile(folder));
        }
        if (!selectedFolders.isEmpty()) {
            AppLogger::info(QStringLiteral("encrypted-hls"),
                            QStringLiteral("Added %1 M3U8S source folders").arg(selectedFolders.size()));
        }
    });
}

void AppViewModel::chooseM3u8sVideoSources()
{
    if (m3u8sPackaging()) return;
    m_fileDialogs.openFiles(trText(QStringLiteral("m3u8s.chooseVideo")),
                           QStandardPaths::writableLocation(QStandardPaths::MoviesLocation),
                           trText(QStringLiteral("m3u8s.videoFiles")) + QStringLiteral(";;") +
                               trText(QStringLiteral("player.allFiles")) + QStringLiteral(" (*)"),
                           [this](const QStringList& files) {
        for (const auto& file : files) addM3u8sVideoSource(QUrl::fromLocalFile(file));
    });
}

void AppViewModel::addM3u8sFolderSource(const QUrl& folder)
{
    clearError();
    if (m3u8sPackaging() || !folder.isLocalFile()) {
        return;
    }
    const QFileInfo folderInfo(folder.toLocalFile());
    if (!folderInfo.exists() || !folderInfo.isDir() || !folderInfo.isReadable() || folderInfo.isSymLink()) {
        setError(trText(QStringLiteral("m3u8s.invalidVideo")));
        return;
    }
    const auto folderPath = QDir::cleanPath(folderInfo.absoluteFilePath());
    const auto duplicate = std::ranges::any_of(m_m3u8sSelectedSources, [&folderPath](const QString& existing) {
        return existing.compare(folderPath,
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
                                Qt::CaseInsensitive
#else
                                Qt::CaseSensitive
#endif
                                ) == 0;
    });
    if (!duplicate) {
        m_m3u8sSelectedSources.append(folderPath);
        emit m3u8sSourceSelectionChanged();
    }
}

void AppViewModel::removeM3u8sSource(int index)
{
    if (m3u8sPackaging() || index < 0 || index >= m_m3u8sSelectedSources.size()) {
        return;
    }
    m_m3u8sSelectedSources.removeAt(index);
    emit m3u8sSourceSelectionChanged();
}

void AppViewModel::clearM3u8sSources()
{
    if (m3u8sPackaging() || m_m3u8sSelectedSources.isEmpty()) {
        return;
    }
    m_m3u8sSelectedSources.clear();
    emit m3u8sSourceSelectionChanged();
}

bool AppViewModel::createM3u8sFromSelectedSources()
{
    clearError();
    if (m3u8sPackaging() || m_m3u8sSelectedSources.isEmpty()) {
        return false;
    }
    QFileInfo outputDirectory(m_m3u8sOutputDirectory);
    if (m_m3u8sOutputMode == QStringLiteral("webdav")) {
        const QFileInfo temporaryDirectory(m_m3u8sTemporaryDirectory);
        if (!temporaryDirectory.exists() || !temporaryDirectory.isDir() || !temporaryDirectory.isWritable()) {
            setError(trText(QStringLiteral("m3u8s.invalidTemporary")));
            return false;
        }
        if (!m_m3u8sWebDavCard || m_m3u8sWebDavServiceId.isEmpty() || m_m3u8sWebDavPath.isEmpty()) {
            setError(trText(QStringLiteral("m3u8s.invalidWebDavOutput")));
            return false;
        }
        const QFileInfo fallback(m_m3u8sFallbackDirectory);
        if (!fallback.exists() || !fallback.isDir() || !fallback.isWritable()) {
            setError(trText(QStringLiteral("m3u8s.invalidFallback")));
            return false;
        }
        if (!prepareM3u8sWebDavPassword()) return false;
        m_m3u8sStagingDirectory = std::make_unique<QTemporaryDir>(
            QDir(temporaryDirectory.absoluteFilePath()).filePath(QStringLiteral("vibe-m3u8s-XXXXXX")));
        if (!m_m3u8sStagingDirectory->isValid()) {
            setError(trText(QStringLiteral("m3u8s.invalidOutput")));
            return false;
        }
        outputDirectory = QFileInfo(m_m3u8sStagingDirectory->path());
    } else if (!outputDirectory.exists() || !outputDirectory.isDir() || !outputDirectory.isWritable()) {
        setError(trText(QStringLiteral("m3u8s.invalidOutput")));
        return false;
    }

    const auto selectedSources = std::exchange(m_m3u8sSelectedSources, {});
    emit m3u8sSourceSelectionChanged();
    const auto outputRoot = outputDirectory.absoluteFilePath();
    const auto segmentDuration = m_m3u8sSegmentDuration;
    auto workflowSettings = WorkflowSettings::snapshot();
    workflowSettings["m3u8s/videoEncoding"] = m_m3u8sVideoEncoding;
    workflowSettings["m3u8s/autoVideoTarget"] = m_m3u8sAutoVideoTarget;
    workflowSettings["m3u8s/autoVideoCodecs"] = m_m3u8sAutoVideoCodecs;
    workflowSettings["m3u8s/audioEncoding"] = m_m3u8sAudioEncoding;
    workflowSettings["m3u8s/videoQuality"] = m_m3u8sVideoQuality;
    workflowSettings["m3u8s/containerFormat"] = m_m3u8sContainerFormat;
    // The temporary-directory control belongs to WebDAV output. Local jobs use
    // the packager's output-directory fallback, including after switching modes.
    workflowSettings["m3u8s/temporaryDirectory"] = m_m3u8sOutputMode == QStringLiteral("webdav")
        ? m_m3u8sTemporaryDirectory : QString();
    const auto parallelJobs = m_m3u8sParallelJobs;

    m_m3u8sStatus = trText(QStringLiteral("m3u8s.discoveringStatus"));
    m_m3u8sBatchCompleted = false;
    m_m3u8sCancelRequested = false;
    m_m3u8sUploading = false;
    m_m3u8sUploadTaskPaths.clear();
    m_m3u8sUploadTaskDone.clear();
    m_m3u8sUploadTaskTotals.clear();
    m_m3u8sUploadDoneBytes = 0;
    m_m3u8sUploadTotalBytes = 0;
    m_m3u8sPendingUploads = 0;
    m_m3u8sUploadFailures = 0;
    m_m3u8sPreparing = true;
    m_m3u8sSourceScanCanceled = std::make_shared<std::atomic_bool>(false);
    emit m3u8sStatusChanged();
    emit m3u8sPackagingChanged();

    using PlanResult = std::expected<EncryptedHlsSourcePlan, QString>;
    auto* watcher = new QFutureWatcher<PlanResult>(this);
    const auto cancelFlag = m_m3u8sSourceScanCanceled;
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, watcher, cancelFlag, segmentDuration, workflowSettings, parallelJobs]() {
        auto plan = watcher->result();
        watcher->deleteLater();
        const auto canceled = cancelFlag->load(std::memory_order_relaxed);
        if (m_m3u8sSourceScanCanceled == cancelFlag) {
            m_m3u8sSourceScanCanceled.reset();
        }
        if (canceled) {
            cleanupM3u8sStagingDirectory();
            m_m3u8sCancelRequested = true;
            m_m3u8sPreparing = false;
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.canceledStatus"));
            emit m3u8sPackagingChanged();
            emit m3u8sStatusChanged();
            return;
        }
        if (!plan) {
            cleanupM3u8sStagingDirectory();
            m_m3u8sPreparing = false;
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.failedStatus"));
            emit m3u8sPackagingChanged();
            emit m3u8sStatusChanged();
            setError(plan.error());
            return;
        }

        EncryptedHlsBatchRequest batch;
        batch.parallelJobs = parallelJobs;
        batch.packages.reserve(plan->sources.size());
        for (const auto& source : plan->sources) {
            EncryptedHlsPackageRequest request;
            request.sourcePath = source.sourcePath;
            request.outputDirectory = source.outputDirectory;
            request.segmentDurationSeconds = segmentDuration;
            WorkflowSettings::applyPackaging(workflowSettings, request);
            batch.packages.append(std::move(request));
        }
        const auto started = m_m3u8sPackager.start(std::move(batch));
        m_m3u8sPreparing = false;
        emit m3u8sPackagingChanged();
        if (!started) {
            cleanupM3u8sStagingDirectory();
            m_m3u8sStatus = trText(QStringLiteral("m3u8s.failedStatus"));
            emit m3u8sStatusChanged();
            setError(started.error());
        }
    });
    watcher->setFuture(QtConcurrent::run(
        [selectedSources, outputRoot, cancelFlag]() {
            return EncryptedHlsSourcePlanner::plan(selectedSources, outputRoot, *cancelFlag);
        }));
    return true;
}

void AppViewModel::chooseFfmpegExecutable()
{
    if (m3u8sPackaging()) {
        return;
    }
#ifdef Q_OS_WIN
    const auto filter = trText(QStringLiteral("m3u8s.ffmpegFilterWindows"));
#else
    const auto filter = trText(QStringLiteral("m3u8s.ffmpegFilter"));
#endif
    const auto startDirectory = m_m3u8sFfmpegPath.isEmpty()
        ? QDir::homePath()
        : QFileInfo(m_m3u8sFfmpegPath).absolutePath();
    m_fileDialogs.openFile(trText(QStringLiteral("m3u8s.chooseFfmpeg")),
                          startDirectory,
                          filter,
                          [this](const QString& executable) {
        if (m3u8sPackaging()) return;
        if (executable.isEmpty()) {
            return;
        }
        setM3u8sFfmpegPath(executable);
    });
}

void AppViewModel::clearFfmpegExecutablePath()
{
    setM3u8sFfmpegPath(QString());
}

void AppViewModel::reprobeFfmpeg()
{
    startFfmpegCapabilityProbe();
}

void AppViewModel::chooseM3u8sOutputDirectory()
{
    if (m3u8sPackaging()) {
        return;
    }
    m_fileDialogs.selectDirectory(trText(QStringLiteral("m3u8s.chooseOutput")),
                          m_m3u8sOutputDirectory.isEmpty() ? defaultM3u8sOutputDirectory() : m_m3u8sOutputDirectory,
                          [this](const QString& directory) {
        if (m3u8sPackaging()) return;
        if (directory.isEmpty()) {
            return;
        }
        m_m3u8sOutputDirectory = QFileInfo(directory).absoluteFilePath();
        m_repository.setM3u8sOutputDirectory(m_m3u8sOutputDirectory);
        emit m3u8sSettingsChanged();
    });
}

void AppViewModel::chooseM3u8sFallbackDirectory()
{
    if (m3u8sPackaging()) {
        return;
    }
    m_fileDialogs.selectDirectory(trText(QStringLiteral("m3u8s.chooseFallback")),
                          m_m3u8sFallbackDirectory.isEmpty() ? defaultM3u8sOutputDirectory() : m_m3u8sFallbackDirectory,
                          [this](const QString& directory) {
        if (m3u8sPackaging()) return;
        if (directory.isEmpty()) {
            return;
        }
        m_m3u8sFallbackDirectory = QFileInfo(directory).absoluteFilePath();
        m_repository.setM3u8sFallbackDirectory(m_m3u8sFallbackDirectory);
        emit m3u8sSettingsChanged();
    });
}

void AppViewModel::chooseM3u8sTemporaryDirectory()
{
    if (m3u8sPackaging()) {
        return;
    }
    m_fileDialogs.selectDirectory(trText(QStringLiteral("m3u8s.chooseTemporary")),
                          m_m3u8sTemporaryDirectory,
                          [this](const QString& directory) {
        if (m3u8sPackaging()) return;
        if (directory.isEmpty()) {
            return;
        }
        m_m3u8sTemporaryDirectory = QFileInfo(directory).absoluteFilePath();
        m_repository.setM3u8sTemporaryDirectory(m_m3u8sTemporaryDirectory);
        emit m3u8sSettingsChanged();
    });
}

void AppViewModel::chooseM3u8sWebDavDirectory()
{
    if (m3u8sPackaging()) {
        return;
    }
    m_m3u8sWebDavPickerHistory.clear();
    m_m3u8sWebDavDirectories.clear();
    m_m3u8sWebDavPickerUrl = QUrl();
    emit m3u8sWebDavPickerChanged();
}

void AppViewModel::selectM3u8sWebDavService(const QString& serviceId)
{
    if (m3u8sPackaging()) {
        return;
    }
    std::optional<ServiceCard> selected;
    for (int row = 0; row < m_services.count(); ++row) {
        const auto card = m_services.cardAt(row);
        if (card && card->server.id == serviceId && card->server.serviceType == ServiceType::WebDAV) {
            selected = *card;
            break;
        }
    }
    if (!selected) {
        return;
    }
    m_m3u8sWebDavCard = selected;
    m_m3u8sWebDavPassword.clear();
    setM3u8sWebDavServiceId(serviceId);
    m_m3u8sWebDavPickerHistory.clear();
    loadM3u8sWebDavDirectory(ensureDirectoryUrl(QUrl(selected->server.baseUrl)));
}

void AppViewModel::openM3u8sWebDavDirectory(int row)
{
    const auto item = m_m3u8sWebDavDirectories.itemAt(row);
    if (!item || !item->directory || !m_m3u8sWebDavCard) {
        return;
    }
    m_m3u8sWebDavPickerHistory.push_back(m_m3u8sWebDavPickerUrl);
    loadM3u8sWebDavDirectory(ensureDirectoryUrl(item->url));
}

void AppViewModel::m3u8sWebDavBack()
{
    if (m_m3u8sWebDavPickerHistory.isEmpty()) {
        return;
    }
    const auto url = m_m3u8sWebDavPickerHistory.takeLast();
    loadM3u8sWebDavDirectory(url);
}

void AppViewModel::useCurrentM3u8sWebDavDirectory()
{
    if (!m_m3u8sWebDavCard || m_m3u8sWebDavPickerUrl.isEmpty()) {
        return;
    }
    m_m3u8sWebDavPath = m_m3u8sWebDavPickerUrl.toString(QUrl::FullyEncoded);
    m_repository.setM3u8sWebDavPath(m_m3u8sWebDavPath);
    emit m3u8sSettingsChanged();
}

bool AppViewModel::prepareM3u8sWebDavPassword()
{
    if (!m_m3u8sWebDavCard) return false;
    if (!m_m3u8sWebDavPassword.isEmpty()) return true;
    const auto server = m_m3u8sWebDavCard->server;
    const auto password = loadWebDavPassword(server);
    if (!m_m3u8sWebDavCard || m_m3u8sWebDavCard->server.id != server.id || hasError()) return false;
    m_m3u8sWebDavPassword = password.value_or(QString{});
    if (m_m3u8sWebDavPassword.isEmpty() && m_currentWebDavCard && m_currentWebDavCard->server.id == server.id) {
        m_m3u8sWebDavPassword = m_webDavPassword;
    }
    return true;
}

void AppViewModel::loadM3u8sWebDavDirectory(const QUrl& url)
{
    if (!m_m3u8sWebDavCard) {
        return;
    }
    const auto generation = ++m_m3u8sWebDavPickerGeneration;
    const auto card = *m_m3u8sWebDavCard;
    clearError();
    if (!prepareM3u8sWebDavPassword()) return;
    const auto password = m_m3u8sWebDavPassword;
    const auto directoryUrl = ensureDirectoryUrl(url);
    m_m3u8sWebDavPickerLoading = true;
    m_m3u8sWebDavPickerUrl = directoryUrl;
    emit m3u8sWebDavPickerChanged();
    m_webDavClient.listDirectory(card.server, password, directoryUrl,
        [this, generation, directoryUrl, serviceId = card.server.id](WebDavListResult result) {
            if (generation != m_m3u8sWebDavPickerGeneration) {
                return;
            }
            m_m3u8sWebDavPickerLoading = false;
            if (!result) {
                if (credentialsRejected(result.error())) {
                    m_serviceCredentials.forget(serviceId);
                    m_m3u8sWebDavPassword.clear();
                }
                m_m3u8sWebDavDirectories.clear();
                setError(result.error().message);
            } else {
                std::vector<WebDavItem> directories;
                for (auto& item : *result) {
                    if (item.directory) {
                        directories.push_back(std::move(item));
                    }
                }
                m_m3u8sWebDavDirectories.setItems(std::move(directories));
            }
            m_m3u8sWebDavPickerUrl = directoryUrl;
            emit m3u8sWebDavPickerChanged();
        });
}

void AppViewModel::openM3u8sConfiguredOutputDirectory()
{
    const QFileInfo outputDirectory(m_m3u8sOutputDirectory);
    if (!outputDirectory.exists() || !outputDirectory.isDir() ||
        !QDesktopServices::openUrl(QUrl::fromLocalFile(outputDirectory.absoluteFilePath()))) {
        setError(trText(QStringLiteral("m3u8s.openFolderFailed")));
    }
}

void AppViewModel::cancelM3u8sPackaging()
{
    m_m3u8sCancelRequested = true;
    if (m_m3u8sSourceScanCanceled) {
        m_m3u8sSourceScanCanceled->store(true, std::memory_order_relaxed);
        emit m3u8sPackagingChanged();
        return;
    }
    m_m3u8sPackager.cancel();
    for (auto it = m_m3u8sUploadTaskPaths.cbegin(); it != m_m3u8sUploadTaskPaths.cend(); ++it) {
        m_transferManager.cancelTask(it.key());
    }
}

void AppViewModel::openTsslStorageDirectory()
{
    const auto directory = m_tsslStore.storageDirectory();
    if (directory.isEmpty() || !QDir().mkpath(directory) ||
        !QDesktopServices::openUrl(QUrl::fromLocalFile(directory))) {
        setError(trText(QStringLiteral("m3u8s.openFolderFailed")));
    }
}

void AppViewModel::chooseDefaultDownloadDirectory()
{
    m_fileDialogs.selectDirectory(trText(QStringLiteral("webdav.defaultDownload")),
                          m_defaultDownloadDirectory,
                          [this](const QString& directory) {
        if (!directory.isEmpty()) {
            setDefaultDownloadDirectory(directory);
        }
    });
}

void AppViewModel::openTransfers()
{
    setTransferDetailFilter(QStringLiteral("all"));
    m_transferManager.clearGroupSelection();
    setCurrentView(QStringLiteral("transfers"));
}

void AppViewModel::cancelTransfer(const QString& taskId)
{
    m_transferManager.cancelTask(taskId);
}

void AppViewModel::pauseTransfer(const QString& taskId)
{
    m_transferManager.pauseTask(taskId);
}

void AppViewModel::resumeTransfer(const QString& taskId)
{
    m_transferManager.resumeTask(taskId);
}

void AppViewModel::retryTransfer(const QString& taskId)
{
    m_transferManager.retryTask(taskId);
}

void AppViewModel::clearFinishedTransfers()
{
    m_transferManager.clearFinished();
}

void AppViewModel::openTransferGroup(const QString& groupId)
{
    setTransferDetailFilter(QStringLiteral("all"));
    m_transferManager.selectGroup(groupId);
}

void AppViewModel::closeTransferGroup()
{
    setTransferDetailFilter(QStringLiteral("all"));
    m_transferManager.clearGroupSelection();
}

bool AppViewModel::unlockPrivacyMode(const QString& pin)
{
    clearError();
    if (m_privacyMode) {
        return true;
    }
    if (!m_repository.privacyPinConfigured()) {
        setError(trText(QStringLiteral("privacy.pinMissing")));
        return false;
    }
    if (!verifyPrivacyPin(pin)) {
        setError(trText(QStringLiteral("privacy.pinWrong")));
        return false;
    }

    m_scheduledPlaybackManager.stop();
    invalidateServiceActivation();
    m_serviceCredentials.clear();
    m_m3u8sWebDavPassword.clear();
    m_privacyMode = true;
    m_webDav.setPrivacyMode(true);
    emit privacyModeChanged();
    setEditingServices(false);
    refreshServiceCards();
    refreshPrivacyCards();
    refreshUsageStats();
    refreshGlobalHistory();
    refreshScheduledPlaybackTasks();
    setCurrentView(QStringLiteral("services"));
    AppLogger::info(QStringLiteral("privacy"), QStringLiteral("Privacy mode enabled"));
    return true;
}

void AppViewModel::exitPrivacyMode()
{
    if (!m_privacyMode) {
        return;
    }

    m_scheduledPlaybackManager.stop();
    m_serviceCredentials.clear();
    m_m3u8sWebDavPassword.clear();
    m_privacyMode = false;
    m_webDav.setPrivacyMode(false);
    emit privacyModeChanged();
    setEditingServices(false);
    backToServices();
    refreshPrivacyCards();
    refreshUsageStats();
    refreshGlobalHistory();
    refreshScheduledPlaybackTasks();
    AppLogger::info(QStringLiteral("privacy"), QStringLiteral("Privacy mode disabled"));
}

void AppViewModel::refreshPrivacyCards()
{
    refreshServiceCards();
}

void AppViewModel::setPrivacyCardPrivate(int row, bool privateMode)
{
    clearError();
    const auto card = m_privacyCards.cardAt(row);
    if (!card) {
        return;
    }
    if (auto result = m_repository.setServerPrivateMode(card->server.id, privateMode); !result) {
        setError(result.error());
        return;
    }
    m_serviceCredentials.forget(card->server.id);
    m_scheduledPlaybackManager.stop();
    applyUsageStats({});
    refreshPrivacyCards();
    refreshServiceCards();
    refreshUsageStats();
    refreshGlobalHistory();
    refreshScheduledPlaybackTasks();
}

bool AppViewModel::changePrivacyPin(const QString& oldPin, const QString& newPin, const QString& confirmPin)
{
    clearError();
    const auto configured = m_repository.privacyPinConfigured();
    if (configured && !verifyPrivacyPin(oldPin)) {
        setError(trText(QStringLiteral("privacy.pinWrong")));
        return false;
    }
    if (newPin != confirmPin) {
        setError(trText(QStringLiteral("privacy.pinMismatch")));
        return false;
    }
    if (!pinLooksValid(newPin)) {
        setError(trText(QStringLiteral("privacy.pinInvalid")));
        return false;
    }

    const auto salt = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_repository.setPrivacyPinHash(salt, privacyPinHash(newPin, salt));
    emit privacyPinChanged();
    AppLogger::info(QStringLiteral("privacy"), QStringLiteral("Privacy PIN updated"));
    return true;
}

void AppViewModel::acceptPendingDownloadWarning(bool accepted)
{
    if (m_pendingDownloadWarningReply) {
        auto reply = std::move(m_pendingDownloadWarningReply);
        m_pendingDownloadWarningReply = {};
        reply(accepted);
    }
}

void AppViewModel::startPendingFolderDownload()
{
    if (m_pendingFolderDownload) {
        auto action = std::move(m_pendingFolderDownload);
        m_pendingFolderDownload = {};
        action();
    }
}

void AppViewModel::moveServiceCard(int row, int direction)
{
    clearError();
    const auto card = m_services.cardAt(row);
    if (!card) {
        return;
    }

    if (auto result = m_repository.moveServer(card->server.id, direction, m_privacyMode); !result) {
        setError(result.error());
        return;
    }
    refreshServiceCards();
}

void AppViewModel::moveServiceCardTo(int fromRow, int toRow)
{
    clearError();
    const auto card = m_services.cardAt(fromRow);
    if (!card) {
        return;
    }

    if (auto result = m_repository.moveServerTo(card->server.id, toRow, m_privacyMode); !result) {
        setError(result.error());
        return;
    }
    refreshServiceCards();
}

QString AppViewModel::trText(const QString& key) const
{
    const auto language = effectiveLanguage(m_languageMode);
    if (key.startsWith(QStringLiteral("restore.")))
        return restoreText(key, language == QStringLiteral("zh_CN"));
    if (language == QStringLiteral("zh_CN") &&
        (key.startsWith(QStringLiteral("webdav.")) ||
         key == QStringLiteral("action.upload") ||
         key == QStringLiteral("action.uploadFolder") ||
         key == QStringLiteral("action.download") ||
         key == QStringLiteral("action.transfers") ||
         key == QStringLiteral("action.choose"))) {
        const auto& webDavTable = webDavChineseTexts();
        if (webDavTable.contains(key)) {
            return webDavTable.value(key);
        }
    }
    if (language == QStringLiteral("zh_CN") && key.startsWith(QStringLiteral("transfers."))) {
        const auto& transferTable = transferChineseTexts();
        if (transferTable.contains(key)) {
            return transferTable.value(key);
        }
    }
    if (language == QStringLiteral("zh_CN") &&
        (key == QStringLiteral("nav.scheduledTasks") || key.startsWith(QStringLiteral("schedule.")))) {
        const auto& scheduledPlaybackTable = scheduledPlaybackChineseTexts();
        if (scheduledPlaybackTable.contains(key)) {
            return scheduledPlaybackTable.value(key);
        }
    }
    if (language == QStringLiteral("zh_CN") && key.startsWith(QStringLiteral("iptv."))) {
        const auto& iptvTable = iptvChineseTexts();
        if (iptvTable.contains(key)) {
            return iptvTable.value(key);
        }
    }
    if (language == QStringLiteral("zh_CN") && (key == QStringLiteral("nav.history") || key.startsWith(QStringLiteral("history.")))) {
        const auto& historyTable = historyChineseTexts();
        if (historyTable.contains(key)) {
            return historyTable.value(key);
        }
    }
    if (language == QStringLiteral("zh_CN") && (key == QStringLiteral("nav.privacy") || key == QStringLiteral("settings.privacy") || key == QStringLiteral("settings.privacyPin") || key.startsWith(QStringLiteral("privacy.")))) {
        const auto& privacyTable = privacyChineseTexts();
        if (privacyTable.contains(key)) {
            return privacyTable.value(key);
        }
    }
    const auto& table = language == QStringLiteral("zh_CN") ? chineseTexts() : englishTexts();
    if (table.contains(key)) {
        return table.value(key);
    }
    return englishTexts().value(key, key);
}

QString AppViewModel::formatSeasonEpisode(const QString& season, const QString& episode) const
{
    const auto seasonText = normalizedNumberText(season);
    const auto episodeText = normalizedNumberText(episode);
    QStringList parts;

    const auto language = effectiveLanguage(m_languageMode);
    if (language == QStringLiteral("zh_CN")) {
        if (!seasonText.isEmpty()) {
            parts.push_back(QStringLiteral("第 %1 季").arg(seasonText));
        }
        if (!episodeText.isEmpty()) {
            parts.push_back(QStringLiteral("第 %1 集").arg(episodeText));
        }
        return parts.join(QLatin1Char(' '));
    }

    if (!seasonText.isEmpty()) {
        parts.push_back(QStringLiteral("Season %1").arg(seasonText));
    }
    if (!episodeText.isEmpty()) {
        parts.push_back(QStringLiteral("Episode %1").arg(episodeText));
    }
    return parts.join(QLatin1Char(' '));
}

QVariantList AppViewModel::featuredColors(const QImage& thumbnail) const
{
    if (thumbnail.isNull()) {
        return {};
    }

    // Keep local hues. Averaging the whole poster tends to cancel complementary
    // colours, especially when a bright subject sits against a cool background.
    const auto image = thumbnail.scaled(48, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QVariantList colors;
    for (int start : {0, 16, 32}) {
        double red = 0, green = 0, blue = 0, total = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = start; x < start + 16; ++x) {
                const auto pixel = image.pixelColor(x, y);
                const auto [low, high] = std::minmax({pixel.redF(), pixel.greenF(), pixel.blueF()});
                const double weight = pixel.alphaF() * (0.12 + high - low);
                red += pixel.redF() * weight;
                green += pixel.greenF() * weight;
                blue += pixel.blueF() * weight;
                total += weight;
            }
        }
        if (total == 0) {
            return {};
        }
        const auto average = QColor::fromRgbF(red / total, green / total, blue / total);
        const auto saturation = std::min(0.82f, average.hsvSaturationF() * 1.55f);
        colors.append(QColor::fromHsvF(average.hsvHueF(), saturation, 0.52f + average.valueF() * 0.36f));
    }
    return colors;
}

QString AppViewModel::formatContinueProgress(double percentage) const
{
    const auto value = qBound(0, qRound(percentage), 100);
    const auto language = effectiveLanguage(m_languageMode);
    if (language == QStringLiteral("zh_CN")) {
        return QStringLiteral("观看到 %1%").arg(value);
    }
    return QStringLiteral("Watched %1%").arg(value);
}

void AppViewModel::deleteServiceCard(int row, bool deleteLocalData)
{
    clearError();
    const auto card = m_services.cardAt(row);
    if (!card) {
        return;
    }

    if (m_pendingServiceCard && m_pendingServiceCard->server.id == card->server.id) {
        invalidateServiceActivation();
    }
    m_serviceCredentials.forget(card->server.id);
    if (auto result = ServiceOperations::remove(m_repository, card->server.id, deleteLocalData,
            (card->server.serviceType == ServiceType::WebDAV && deleteLocalData)
                || card->server.serviceType == ServiceType::Navidrome); !result) {
        setError(result.error());
        return;
    }
    if (m_session && m_session->server.id == card->server.id) {
        m_session.reset();
        emit loggedInChanged();
        emit currentUserChanged();
        emit currentServerChanged();
    }
    if (m_currentIptvCard && m_currentIptvCard->server.id == card->server.id) {
        clearIptvState();
        if (m_currentView == QStringLiteral("iptv")) {
            setCurrentView(QStringLiteral("services"));
        }
    }
    if (m_navidrome.active() && m_navidrome.server().id == card->server.id) backToServices();
    if (m_currentWebDavCard && m_currentWebDavCard->server.id == card->server.id) {
        clearWebDavState();
        if (m_currentView == QStringLiteral("webdav")) {
            setCurrentView(QStringLiteral("services"));
        }
    }
    refreshServiceCards();
    refreshGlobalHistory();
}

void AppViewModel::logout()
{
    m_serviceCredentials.clear();
    m_m3u8sWebDavPassword.clear();
    m_navidrome.reset();
    AppLogger::info(QStringLiteral("auth"), QStringLiteral("Logout requested"));
    invalidateServiceActivation();
    invalidateHomeLoading();
    setLoading(false);
    m_session.reset();
    setPendingServiceCard(std::nullopt);
    clearIptvState();
    clearWebDavState();
    m_currentLibrary.reset();
    clearMediaDirectoryState();
    clearServerSearchState();
    m_selectedItem.reset();
    clearSeriesDetails();
    syncSelectedPeople();
    clearCurrentPlayback();
    m_libraries.clear();
    m_continueItems.clear();
    m_recommendedItems.clear();
    resetEmbyRecommendationRuntimeState();
    m_items.clear();
    emit loggedInChanged();
    emit currentUserChanged();
    emit currentServerChanged();
    emit currentLibraryChanged();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("services"));
}

void AppViewModel::backToServices()
{
    m_navidrome.reset();
    ++m_serviceEditorRevision;
    invalidateServiceActivation();
    invalidateHomeLoading();
    setLoading(false);
    m_initialServiceLoadActive = false;
    m_initialServiceHasValidData = false;
    m_initialServiceError.clear();
    m_session.reset();
    setPendingServiceCard(std::nullopt);
    clearIptvState();
    clearWebDavState();
    clearLocalMediaDirectory();
    m_currentLibrary.reset();
    clearMediaDirectoryState();
    clearServerSearchState();
    m_selectedItem.reset();
    clearSeriesDetails();
    syncSelectedPeople();
    clearCurrentPlayback();
    m_libraries.clear();
    m_continueItems.clear();
    m_recommendedItems.clear();
    resetEmbyRecommendationRuntimeState();
    m_items.clear();
    emit loggedInChanged();
    emit currentUserChanged();
    emit currentServerChanged();
    emit currentLibraryChanged();
    emit selectedItemChanged();
    emit playbackChanged();
    refreshServiceCards();
    setCurrentView(QStringLiteral("services"));
}

void AppViewModel::backToHome()
{
    if (m_navidrome.active()) {
        if (m_currentView == "player") minimizeWebDavAudioPlayer();
        else if (!m_navidrome.back()) backToServices();
        return;
    }
    if (m_currentWebDavCard) {
        if (m_currentView == QStringLiteral("webdav")) {
            backToServices();
            return;
        }
        clearCurrentPlayback();
        emit playbackChanged();
        setCurrentView(QStringLiteral("webdav"));
        return;
    }
    if (m_currentIptvCard) {
        if (m_currentView == QStringLiteral("iptv")) {
            backToServices();
            return;
        }
        clearCurrentPlayback();
        emit playbackChanged();
        setCurrentView(QStringLiteral("iptv"));
        return;
    }

    m_currentLibrary.reset();
    clearMediaDirectoryState();
    clearServerSearchState();
    m_selectedItem.reset();
    clearSeriesDetails();
    syncSelectedPeople();
    clearCurrentPlayback();
    m_items.clear();
    emit currentLibraryChanged();
    emit selectedItemChanged();
    emit playbackChanged();
    if (m_session) {
        setCurrentView(QStringLiteral("home"));
    } else {
        setCurrentView(QStringLiteral("services"));
    }
}

void AppViewModel::mediaLibraryBack()
{
    if (!m_currentLibrary) {
        backToHome();
        return;
    }

    if (m_mediaParentHistory.empty()) {
        backToHome();
        return;
    }

    const auto previous = m_mediaParentHistory.back();
    m_mediaParentHistory.pop_back();
    resetMediaDirectory(previous.first, previous.second);
    loadMediaDirectory(true);
}

void AppViewModel::mediaDetailsBack()
{
    if (m_detailsReturnToSearch && !m_activeServerSearchTerm.isEmpty()) {
        m_detailsReturnToSearch = false;
        m_selectedItem.reset();
        clearSeriesDetails();
        syncSelectedPeople();
        clearCurrentPlayback();
        emit selectedItemChanged();
        emit playbackChanged();
        setCurrentView(QStringLiteral("search"));
        return;
    }

    if (!m_currentLibrary) {
        backToHome();
        return;
    }

    m_selectedItem.reset();
    clearSeriesDetails();
    syncSelectedPeople();
    clearCurrentPlayback();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("library"));
}

void AppViewModel::openSettings()
{
    clearSeriesDetails();
    clearCurrentPlayback();
    emit playbackChanged();
    setCurrentView(QStringLiteral("settings"));
    if (m_session && m_session->server.serviceType == ServiceType::Emby
        && m_repository.embyRecommendationAvailableGenres().isEmpty()) {
        refreshEmbyRecommendationGenres();
    }
}

void AppViewModel::openHistoryStats()
{
    clearSeriesDetails();
    clearCurrentPlayback();
    flushPendingUsageStats(false);
    refreshUsageStats();
    emit playbackChanged();
    setCurrentView(QStringLiteral("history"));
}

void AppViewModel::refreshHistoryStats()
{
    flushPendingUsageStats(false);
    refreshUsageStats();
}

void AppViewModel::openScheduledPlaybackTasks()
{
    clearError();
    refreshScheduledEmbySources();
    refreshScheduledPlaybackTasks();
    setCurrentView(QStringLiteral("scheduledTasks"));
}

void AppViewModel::beginAddScheduledPlaybackTask()
{
    m_scheduledTaskEditingId.clear();
    m_scheduledTaskSourceIndex = m_scheduledEmbySources.count() > 0 ? 0 : -1;
    m_scheduledTaskDurationMinutes = 90;
    m_scheduledTaskScheduleType = QString::fromLatin1(ScheduledPlaybackSchedule::manualType);
    m_scheduledTaskStartHour = 12;
    m_scheduledTaskStartMinute = 0;
    m_scheduledTaskWeekday = QDate::currentDate().dayOfWeek();
    m_scheduledTaskMonthDay = QDate::currentDate().day();
    m_scheduledTaskCustomMonthDays = { QDate::currentDate().day() };
    m_scheduledTaskEnabled = true;
    emit scheduledTaskEditorChanged();
}

void AppViewModel::editScheduledPlaybackTask(int row)
{
    const auto task = m_scheduledPlaybackTasks.taskAt(row);
    if (!task) {
        return;
    }

    m_scheduledTaskEditingId = task->id;
    auto sourceIndex = -1;
    for (auto index = 0; index < m_scheduledEmbySources.count(); ++index) {
        const auto card = m_scheduledEmbySources.cardAt(index);
        if (card && card->server.id == task->serverId) {
            sourceIndex = index;
            break;
        }
    }
    m_scheduledTaskSourceIndex = sourceIndex;
    m_scheduledTaskDurationMinutes = task->durationMinutes;
    m_scheduledTaskScheduleType = ScheduledPlaybackSchedule::isSupportedType(task->scheduleType)
        ? task->scheduleType
        : QString::fromLatin1(ScheduledPlaybackSchedule::manualType);
    const auto startTime = QTime::fromString(task->startTime, QStringLiteral("HH:mm"));
    m_scheduledTaskStartHour = startTime.isValid() ? startTime.hour() : 12;
    m_scheduledTaskStartMinute = startTime.isValid() ? startTime.minute() : 0;
    const auto weeklyDays = ScheduledPlaybackSchedule::parseDays(task->scheduleDays, 1, 7);
    const auto monthlyDays = ScheduledPlaybackSchedule::parseDays(task->scheduleDays, 1, 31);
    m_scheduledTaskWeekday = weeklyDays.isEmpty() ? QDate::currentDate().dayOfWeek() : weeklyDays.front();
    m_scheduledTaskMonthDay = monthlyDays.isEmpty() ? QDate::currentDate().day() : monthlyDays.front();
    m_scheduledTaskCustomMonthDays = monthlyDays.isEmpty()
        ? QList<int> { QDate::currentDate().day() }
        : monthlyDays;
    m_scheduledTaskEnabled = task->enabled;
    emit scheduledTaskEditorChanged();
}

bool AppViewModel::saveScheduledPlaybackTask()
{
    return saveScheduledPlaybackTaskInternal(false);
}

bool AppViewModel::saveAndRunScheduledPlaybackTask()
{
    return saveScheduledPlaybackTaskInternal(true);
}

void AppViewModel::toggleScheduledTaskCustomMonthDay(int day)
{
    if (day < 1 || day > 31) {
        return;
    }
    if (m_scheduledTaskCustomMonthDays.contains(day)) {
        m_scheduledTaskCustomMonthDays.removeAll(day);
    } else {
        m_scheduledTaskCustomMonthDays.push_back(day);
        std::ranges::sort(m_scheduledTaskCustomMonthDays);
    }
    emit scheduledTaskEditorChanged();
}

std::optional<ScheduledPlaybackTask> AppViewModel::scheduledPlaybackTaskFromEditor()
{
    const auto source = m_scheduledEmbySources.cardAt(m_scheduledTaskSourceIndex);
    if (!source || source->server.serviceType != ServiceType::Emby || !source->hasSession) {
        setError(trText(QStringLiteral("schedule.errorSource")));
        return std::nullopt;
    }

    auto startTime = QStringLiteral("manual");
    auto scheduleDays = QStringLiteral("");
    if (m_scheduledTaskScheduleType != QLatin1String(ScheduledPlaybackSchedule::manualType)) {
        startTime = QStringLiteral("%1:%2")
            .arg(m_scheduledTaskStartHour, 2, 10, QLatin1Char('0'))
            .arg(m_scheduledTaskStartMinute, 2, 10, QLatin1Char('0'));
    }
    if (m_scheduledTaskScheduleType == QLatin1String(ScheduledPlaybackSchedule::weeklyType)) {
        scheduleDays = ScheduledPlaybackSchedule::serializeDays({ m_scheduledTaskWeekday }, 1, 7);
    } else if (m_scheduledTaskScheduleType == QLatin1String(ScheduledPlaybackSchedule::monthlyType)) {
        scheduleDays = ScheduledPlaybackSchedule::serializeDays({ m_scheduledTaskMonthDay }, 1, 31);
    } else if (m_scheduledTaskScheduleType == QLatin1String(ScheduledPlaybackSchedule::customMonthlyType)) {
        scheduleDays = ScheduledPlaybackSchedule::serializeDays(m_scheduledTaskCustomMonthDays, 1, 31);
        if (scheduleDays.isEmpty()) {
            setError(trText(QStringLiteral("schedule.errorCustomDays")));
            return std::nullopt;
        }
    }

    auto lastRunDate = QStringLiteral("");
    for (auto row = 0; row < m_scheduledPlaybackTasks.count(); ++row) {
        const auto existing = m_scheduledPlaybackTasks.taskAt(row);
        if (existing && existing->id == m_scheduledTaskEditingId &&
            existing->scheduleType == m_scheduledTaskScheduleType &&
            existing->startTime == startTime && existing->scheduleDays == scheduleDays) {
            lastRunDate = existing->lastRunDate;
            break;
        }
    }

    return ScheduledPlaybackTask {
        .id = m_scheduledTaskEditingId.isEmpty()
            ? QUuid::createUuid().toString(QUuid::WithoutBraces)
            : m_scheduledTaskEditingId,
        .serverId = source->server.id,
        .serverName = source->server.name,
        .username = source->server.username,
        .scheduleType = m_scheduledTaskScheduleType,
        .startTime = startTime,
        .scheduleDays = scheduleDays,
        .durationMinutes = std::clamp(m_scheduledTaskDurationMinutes, 5, 720),
        .enabled = m_scheduledTaskEnabled,
        .lastRunDate = lastRunDate,
        .privateMode = source->server.privateMode,
    };
}

bool AppViewModel::saveScheduledPlaybackTaskInternal(bool runNow)
{
    clearError();
    if (runNow && (scheduledPlaybackActive() || scheduledPlaybackWaiting())) {
        setError(trText(QStringLiteral("schedule.errorBusy")));
        return false;
    }

    const auto task = scheduledPlaybackTaskFromEditor();
    if (!task) {
        return false;
    }
    if (auto result = m_repository.saveScheduledPlaybackTask(*task); !result) {
        setError(result.error());
        return false;
    }

    refreshScheduledPlaybackTasks();
    if (runNow) {
        m_scheduledPlaybackManager.runNow(*task);
    }
    return true;
}

void AppViewModel::deleteScheduledPlaybackTask(int row)
{
    clearError();
    const auto task = m_scheduledPlaybackTasks.taskAt(row);
    if (!task) {
        return;
    }
    if (scheduledPlaybackActive() || scheduledPlaybackWaiting()) {
        m_scheduledPlaybackManager.stop();
    }
    if (auto result = m_repository.deleteScheduledPlaybackTask(task->id); !result) {
        setError(result.error());
        return;
    }
    refreshScheduledPlaybackTasks();
}

void AppViewModel::runScheduledPlaybackTaskNow(int row)
{
    clearError();
    if (scheduledPlaybackActive() || scheduledPlaybackWaiting()) {
        setError(trText(QStringLiteral("schedule.errorBusy")));
        return;
    }
    const auto task = m_scheduledPlaybackTasks.taskAt(row);
    if (!task) {
        return;
    }
    m_scheduledPlaybackManager.runNow(*task);
}

void AppViewModel::stopScheduledPlayback()
{
    m_scheduledPlaybackManager.stop();
}

void AppViewModel::resolveMissedScheduledPlaybackTasks(bool runNow)
{
    m_scheduledPlaybackManager.resolveMissedTasks(runNow);
}

QString AppViewModel::formatScheduledPlaybackSchedule(const QString& scheduleType,
                                                      const QString& startTime,
                                                      const QString& scheduleDays) const
{
    if (scheduleType == QLatin1String(ScheduledPlaybackSchedule::manualType)) {
        return trText(QStringLiteral("schedule.manual"));
    }

    const auto time = QTime::fromString(startTime, QStringLiteral("HH:mm"));
    const auto timeText = time.isValid() ? time.toString(QStringLiteral("HH:mm")) : QStringLiteral("--:--");
    const auto chinese = effectiveLanguage(m_languageMode) == QStringLiteral("zh_CN");

    if (scheduleType == QLatin1String(ScheduledPlaybackSchedule::dailyType)) {
        return chinese
            ? QStringLiteral("每天 %1").arg(timeText)
            : QStringLiteral("Every day at %1").arg(timeText);
    }

    if (scheduleType == QLatin1String(ScheduledPlaybackSchedule::weeklyType)) {
        const auto days = ScheduledPlaybackSchedule::parseDays(scheduleDays, 1, 7);
        const auto weekday = days.isEmpty() ? 1 : days.front();
        const auto weekdayText = trText(QStringLiteral("schedule.weekday%1").arg(weekday));
        return chinese
            ? QStringLiteral("每周%1 %2").arg(weekdayText.mid(2), timeText)
            : QStringLiteral("Every %1 at %2").arg(weekdayText, timeText);
    }

    const auto days = ScheduledPlaybackSchedule::parseDays(scheduleDays, 1, 31);
    QStringList dayTexts;
    dayTexts.reserve(days.size());
    for (const auto day : days) {
        dayTexts.push_back(QString::number(day));
    }
    const auto joinedDays = dayTexts.join(chinese ? QStringLiteral("、") : QStringLiteral(", "));
    if (scheduleType == QLatin1String(ScheduledPlaybackSchedule::monthlyType)) {
        const auto dayText = dayTexts.isEmpty() ? QStringLiteral("1") : dayTexts.front();
        return chinese
            ? QStringLiteral("每月 %1 日 %2").arg(dayText, timeText)
            : QStringLiteral("Day %1 of every month at %2").arg(dayText, timeText);
    }
    if (scheduleType == QLatin1String(ScheduledPlaybackSchedule::customMonthlyType)) {
        return chinese
            ? QStringLiteral("每月 %1 日 · %2").arg(joinedDays, timeText)
            : QStringLiteral("Monthly on days %1 at %2").arg(joinedDays, timeText);
    }

    return trText(QStringLiteral("schedule.manual"));
}

QString AppViewModel::formatDuration(qint64 seconds) const
{
    const auto normalized = std::max<qint64>(0, seconds);
    const auto hours = normalized / 3600;
    const auto minutes = (normalized % 3600) / 60;
    const auto remainingSeconds = normalized % 60;
    if (hours > 0) {
        return effectiveLanguage(m_languageMode) == QStringLiteral("zh_CN")
            ? QStringLiteral("%1 小时 %2 分钟").arg(hours).arg(minutes)
            : QStringLiteral("%1h %2m").arg(hours).arg(minutes);
    }
    if (minutes > 0) {
        return effectiveLanguage(m_languageMode) == QStringLiteral("zh_CN")
            ? QStringLiteral("%1 分钟 %2 秒").arg(minutes).arg(remainingSeconds)
            : QStringLiteral("%1m %2s").arg(minutes).arg(remainingSeconds);
    }
    return effectiveLanguage(m_languageMode) == QStringLiteral("zh_CN")
        ? QStringLiteral("%1 秒").arg(remainingSeconds)
        : QStringLiteral("%1s").arg(remainingSeconds);
}

void AppViewModel::refreshHome()
{
    if (!m_session) {
        return;
    }

    // The quiet cache-refresh pass bypasses the visible-request counter so a
    // late callback can never consume the next visit's loading state. The
    // flag is single-shot: only the warm revalidation scheduled right after a
    // cached home entry is quiet; a manual refresh shows the spinner.
    const auto quiet = std::exchange(m_homeCacheRefreshing, false);
    // Stamp both paths: freshly (re)validated data is fresh enough to serve
    // the next cached-entry window too.
    m_lastHomeRefreshAt = QDateTime::currentDateTimeUtc();
    // Libraries and resume items are the essential home payload.  Start them
    // first so the initial visit can be released as soon as either collection
    // contains usable data; recommendations continue in the background.
    refreshLibraries(quiet);
    refreshContinueWatching(quiet);
    refreshRecommendations(false, quiet);
}

void AppViewModel::refreshEmbyRecommendations()
{
    clearError();
    if (m_embyRecommendationRefreshing) {
        return;
    }

    if (m_session && m_session->server.serviceType == ServiceType::Emby) {
        refreshRecommendations(true);
        return;
    }

    if (auto result = m_repository.clearEmbyRecommendationCaches(); !result) {
        AppLogger::warning(QStringLiteral("recommendations"),
                           QStringLiteral("Clear Emby recommendation caches failed: %1").arg(result.error()));
        m_embyRecommendationStatus = QStringLiteral("failed");
    } else {
        m_embyRecommendationUpdatedAt = {};
        m_embyRecommendationStatus = QStringLiteral("queued");
    }
    emit embyRecommendationSettingsChanged();
}

void AppViewModel::refreshLibraries(bool quiet)
{
    if (!m_session) {
        return;
    }

    if (!quiet) {
        clearError();
    }
    m_currentLibrary.reset();
    clearMediaDirectoryState();
    m_items.clear();
    emit currentLibraryChanged();

    const auto serverId = m_session->server.id;
    const auto requestGeneration = m_homeRequestGeneration;
    auto* client = clientFor(m_session->server.serviceType);
    if (!quiet) {
        beginHomeLoading();
        setLoading(true);
    }
    AppLogger::info(QStringLiteral("library"),
                    QStringLiteral("Fetching libraries from %1").arg(QUrl(m_session->server.baseUrl).host()));
    client->fetchLibraries(*m_session, [this, serverId, requestGeneration, quiet](LibraryResult result) {
        if (requestGeneration != m_homeRequestGeneration) {
            return;
        }
        if (!m_session || m_session->server.id != serverId) {
            if (!quiet) {
                endHomeLoading();
            }
            return;
        }
        if (!result) {
            if (credentialsRejected(result.error())) m_serviceCredentials.forget(serverId);
            AppLogger::warning(QStringLiteral("library"), QStringLiteral("Fetch libraries failed: %1").arg(displayNetworkError(result.error())));
            if (quiet) {
                return;   // Keep the cached rails; log-only failure.
            }
            const auto message = displayNetworkError(result.error());
            if (m_initialServiceLoadActive) {
                m_initialServiceError = message;
                endHomeLoading();
                return;
            }
            endHomeLoading();
            setLoading(false);
            setError(message);
            return;
        }
        AppLogger::info(QStringLiteral("library"), QStringLiteral("Fetched %1 libraries").arg(result->size()));
        if (m_initialServiceLoadActive && !quiet && !result->empty()) {
            m_initialServiceHasValidData = true;
        }
        m_libraries.setLibraries(std::move(*result));
        if (quiet) {
            return;
        }
        endHomeLoading();
        if (!m_initialServiceLoadActive) {
            setLoading(false);
        }
    });
}

void AppViewModel::searchMediaServer()
{
    if (!serverSearchAvailable()) {
        return;
    }

    const auto normalizedTerm = m_serverSearchText.trimmed();
    if (normalizedTerm.isEmpty()) {
        clearServerSearch();
        return;
    }

    clearError();
    ++m_serverSearchRequestGeneration;
    m_serverSearchLoading = false;
    m_serverSearchText = normalizedTerm;
    m_activeServerSearchTerm = normalizedTerm;
    m_detailsReturnToSearch = false;
    m_serverSearchResults.clear();
    m_serverSearchNextStartIndex = 0;
    m_serverSearchHasMore = true;
    emit serverSearchChanged();
    setCurrentView(QStringLiteral("search"));
    loadServerSearchResults(false);
}

void AppViewModel::clearServerSearch()
{
    clearServerSearchState();
    if (m_session) {
        setCurrentView(QStringLiteral("home"));
    }
}

void AppViewModel::loadMoreServerSearchResults()
{
    loadServerSearchResults(false);
}

void AppViewModel::openServerSearchItem(int row)
{
    const auto item = m_serverSearchResults.itemAt(row);
    if (!item) {
        return;
    }
    openMediaItemDetails(*item, true);
}

void AppViewModel::refreshContinueWatching(bool quiet)
{
    if (!m_session) {
        return;
    }

    const auto serverId = m_session->server.id;
    const auto requestGeneration = m_homeRequestGeneration;
    auto* client = clientFor(m_session->server.serviceType);
    if (!quiet) {
        beginHomeLoading();
    }
    AppLogger::info(QStringLiteral("continue"), QStringLiteral("Fetching resume items from %1").arg(QUrl(m_session->server.baseUrl).host()));
    client->fetchContinueWatching(*m_session, 24, [this, serverId, requestGeneration, quiet](ItemResult result) {
        if (requestGeneration != m_homeRequestGeneration) {
            return;
        }
        if (!m_session || m_session->server.id != serverId) {
            if (!quiet) {
                endHomeLoading();
            }
            return;
        }
        if (!result) {
            if (credentialsRejected(result.error())) m_serviceCredentials.forget(serverId);
            AppLogger::warning(QStringLiteral("continue"), QStringLiteral("Fetch resume items failed: %1").arg(displayNetworkError(result.error())));
            const auto message = displayNetworkError(result.error());
            if (quiet) {
                return;
            }
            if (m_initialServiceLoadActive) {
                m_initialServiceError = message;
                endHomeLoading();
                return;
            }
            endHomeLoading();
            setError(message);
            return;
        }
        auto items = std::move(*result);
        mergeRecentPlaybackProgress(items);
        if (m_initialServiceLoadActive && !quiet && !items.empty()) {
            m_initialServiceHasValidData = true;
        }
        m_continueItems.setItems(std::move(items));
        if (!quiet) {
            endHomeLoading();
        }
    });
}

void AppViewModel::refreshRecommendations(bool force, bool quiet)
{
    if (!m_session
        || (m_session->server.serviceType != ServiceType::Emby
            && m_session->server.serviceType != ServiceType::Jellyfin)) {
        m_recommendedItems.clear();
        return;
    }

    const auto serviceType = m_session->server.serviceType;
    if (serviceType == ServiceType::Emby && m_embyRecommendationRefreshing) {
        return;
    }

    const auto serverId = m_session->server.id;
    const auto userId = m_session->userId;
    const auto requestGeneration = m_homeRequestGeneration;
    const auto needsGenreOptions = m_repository.embyRecommendationAvailableGenres().isEmpty();
    if (serviceType == ServiceType::Emby) {
        const auto cached = m_repository.loadEmbyRecommendationCache(serverId, userId);
        if (!cached) {
            AppLogger::warning(QStringLiteral("recommendations"),
                               QStringLiteral("Load Emby recommendation cache failed: %1").arg(cached.error()));
        } else if (cached->has_value()) {
            const auto decoded = EmbyRecommendationCache::deserialize((*cached)->payload, m_session->accessToken);
            if (!decoded) {
                AppLogger::warning(QStringLiteral("recommendations"), decoded.error());
            } else {
                if (m_initialServiceLoadActive && !decoded->empty()) {
                    m_initialServiceHasValidData = true;
                }
                m_unfilteredEmbyRecommendations = *decoded;
                m_embyRecommendationUpdatedAt = (*cached)->refreshedAt;
                m_embyRecommendationStatus = QStringLiteral("updated");
                mergeEmbyRecommendationGenresFromItems();
                applyEmbyRecommendationFilter();
                emit embyRecommendationSettingsChanged();
                if (!force && EmbyRecommendationCache::refreshedToday((*cached)->refreshedAt)) {
                    if (needsGenreOptions) {
                        refreshEmbyRecommendationGenres();
                    }
                    AppLogger::info(QStringLiteral("recommendations"),
                                    QStringLiteral("Using today's cached Emby recommendations for %1")
                                        .arg(QUrl(m_session->server.baseUrl).host()));
                    // A valid cache is enough to render the recommendation
                    // rail.  Do not keep the whole home page behind a slow
                    // Suggestions request or genre lookup.
                    if (m_initialServiceLoadActive && m_initialServiceHasValidData) {
                        completeInitialServiceLoad();
                    }
                    return;
                }
            }
        }
    }

    if (!quiet) {
        beginHomeLoading();
    }
    if (serviceType == ServiceType::Emby) {
        refreshEmbyRecommendationGenres();
        m_embyRecommendationRefreshing = true;
        m_embyRecommendationStatus = QStringLiteral("refreshing");
        emit embyRecommendationSettingsChanged();
    }
    AppLogger::info(QStringLiteral("recommendations"),
                    QStringLiteral("Fetching %1 suggested series from %2")
                        .arg(serviceType == ServiceType::Emby ? QStringLiteral("Emby") : QStringLiteral("Jellyfin"),
                             QUrl(m_session->server.baseUrl).host()));
    auto handleResult = [this, serverId, userId, serviceType, requestGeneration, quiet](ItemResult result) {
        if (requestGeneration != m_homeRequestGeneration) {
            return;
        }
        if (!m_session || m_session->server.id != serverId || m_session->userId != userId) {
            if (!quiet) {
                endHomeLoading();
            }
            return;
        }
        if (serviceType == ServiceType::Emby) {
            m_embyRecommendationRefreshing = false;
        }
        if (!result) {
            if (credentialsRejected(result.error())) m_serviceCredentials.forget(serverId);
            if (serviceType == ServiceType::Emby) {
                m_embyRecommendationStatus = QStringLiteral("failed");
                emit embyRecommendationSettingsChanged();
            } else if (!quiet) {
                m_recommendedItems.clear();
            }
            const auto message = displayNetworkError(result.error());
            if (quiet) {
                AppLogger::warning(QStringLiteral("recommendations"),
                                   QStringLiteral("Background suggestion refresh failed: %1")
                                       .arg(message));
                return;
            }
            if (m_initialServiceLoadActive) {
                m_initialServiceError = message;
                endHomeLoading();
                return;
            }
            endHomeLoading();
            AppLogger::warning(QStringLiteral("recommendations"),
                               QStringLiteral("Fetch suggested series failed: %1")
                                   .arg(message));
            return;
        }
        if (serviceType == ServiceType::Emby) {
            if (m_initialServiceLoadActive && !quiet && !result->empty()) {
                m_initialServiceHasValidData = true;
            }
            m_unfilteredEmbyRecommendations = std::move(*result);
            const auto refreshedAt = QDateTime::currentDateTimeUtc();
            const auto payload = EmbyRecommendationCache::serialize(m_unfilteredEmbyRecommendations);
            if (auto saved = m_repository.saveEmbyRecommendationCache(serverId, userId, payload, refreshedAt); !saved) {
                AppLogger::warning(QStringLiteral("recommendations"),
                                   QStringLiteral("Save Emby recommendation cache failed: %1").arg(saved.error()));
            }
            m_embyRecommendationUpdatedAt = refreshedAt;
            m_embyRecommendationStatus = QStringLiteral("updated");
            mergeEmbyRecommendationGenresFromItems();
            applyEmbyRecommendationFilter();
            emit embyRecommendationSettingsChanged();
            if (!quiet) {
                endHomeLoading();
            }
            return;
        }
        if (m_initialServiceLoadActive && !quiet && !result->empty()) {
            m_initialServiceHasValidData = true;
        }
        m_recommendedItems.setItems(std::move(*result));
        if (!quiet) {
            endHomeLoading();
        }
    };

    if (serviceType == ServiceType::Emby) {
        m_embyClient.fetchSuggestedSeries(*m_session, embyRecommendationFetchLimit, std::move(handleResult));
    } else {
        m_jellyfinClient.fetchSuggestedSeries(*m_session, 8, std::move(handleResult));
    }

    // A stale but usable cache may already have populated the home rail.  It
    // is safe to enter home now while the network refresh updates that rail.
    if (m_initialServiceLoadActive && !quiet && m_initialServiceHasValidData) {
        completeInitialServiceLoad();
    }
}

void AppViewModel::applyEmbyRecommendationFilter()
{
    if (!m_session || m_session->server.serviceType != ServiceType::Emby) {
        return;
    }
    m_recommendedItems.setItems(EmbyRecommendationCache::filtered(
        m_unfilteredEmbyRecommendations,
        m_repository.embyRecommendationExcludedGenres(),
        embyRecommendationVisibleLimit));
}

bool AppViewModel::mergeEmbyRecommendationGenres(const QStringList& genres)
{
    auto availableGenres = m_repository.embyRecommendationAvailableGenres();
    const auto previousGenres = availableGenres;
    for (const auto& genre : genres) {
        const auto normalized = genre.trimmed();
        if (!normalized.isEmpty() && !availableGenres.contains(normalized, Qt::CaseInsensitive)) {
            availableGenres.append(normalized);
        }
    }
    std::sort(availableGenres.begin(), availableGenres.end(), [](const QString& left, const QString& right) {
        return left.localeAwareCompare(right) < 0;
    });
    if (availableGenres == previousGenres) {
        return false;
    }
    m_repository.setEmbyRecommendationAvailableGenres(availableGenres);
    return true;
}

bool AppViewModel::mergeEmbyRecommendationGenresFromItems()
{
    QStringList genres;
    for (const auto& item : m_unfilteredEmbyRecommendations) {
        genres.append(item.genres.split(QLatin1Char(','), Qt::SkipEmptyParts));
    }
    return mergeEmbyRecommendationGenres(genres);
}

void AppViewModel::refreshEmbyRecommendationGenres()
{
    if (!m_session || m_session->server.serviceType != ServiceType::Emby
        || m_embyRecommendationGenresLoading) {
        return;
    }

    const auto serverId = m_session->server.id;
    const auto requestGeneration = m_homeRequestGeneration;
    const auto requestId = ++m_embyRecommendationGenreRequestId;
    m_embyRecommendationGenresLoading = true;
    emit embyRecommendationSettingsChanged();
    m_embyClient.fetchSeriesGenres(*m_session, [this, serverId, requestId, requestGeneration](GenreResult result) {
        const auto isLatestRequest = requestId == m_embyRecommendationGenreRequestId;
        if (isLatestRequest) {
            m_embyRecommendationGenresLoading = false;
        }
        if (requestGeneration != m_homeRequestGeneration) {
            if (isLatestRequest) emit embyRecommendationSettingsChanged();
            return;
        }
        if (!result) {
            AppLogger::warning(QStringLiteral("recommendations"),
                               QStringLiteral("Fetch Emby series genres failed for service %1: %2")
                                   .arg(serverId, displayNetworkError(result.error())));
            if (isLatestRequest) {
                emit embyRecommendationSettingsChanged();
            }
            return;
        }

        const auto genresChanged = mergeEmbyRecommendationGenres(*result);
        if (isLatestRequest || genresChanged) {
            emit embyRecommendationSettingsChanged();
        }
    });
}

void AppViewModel::resetEmbyRecommendationRuntimeState()
{
    const auto changed = m_embyRecommendationRefreshing
        || m_embyRecommendationGenresLoading
        || m_embyRecommendationUpdatedAt.isValid()
        || m_embyRecommendationStatus != QStringLiteral("idle");
    m_unfilteredEmbyRecommendations.clear();
    m_embyRecommendationUpdatedAt = {};
    m_embyRecommendationStatus = QStringLiteral("idle");
    m_embyRecommendationRefreshing = false;
    m_embyRecommendationGenresLoading = false;
    ++m_embyRecommendationGenreRequestId;
    if (changed) {
        emit embyRecommendationSettingsChanged();
    }
}

void AppViewModel::clearServerSearchState(bool clearText)
{
    ++m_serverSearchRequestGeneration;
    m_serverSearchLoading = false;
    m_activeServerSearchTerm.clear();
    m_serverSearchNextStartIndex = 0;
    m_serverSearchHasMore = false;
    m_detailsReturnToSearch = false;
    m_serverSearchResults.clear();
    if (clearText) {
        m_serverSearchText.clear();
    }
    emit serverSearchChanged();
}

void AppViewModel::loadServerSearchResults(bool resetItems)
{
    if (!serverSearchAvailable() || m_activeServerSearchTerm.isEmpty() || m_serverSearchLoading) {
        return;
    }
    if (!resetItems && !m_serverSearchHasMore) {
        return;
    }

    if (resetItems) {
        m_serverSearchResults.clear();
        m_serverSearchNextStartIndex = 0;
        m_serverSearchHasMore = true;
    }

    const auto requestTerm = m_activeServerSearchTerm;
    const auto requestStartIndex = m_serverSearchNextStartIndex;
    const auto generation = ++m_serverSearchRequestGeneration;
    m_serverSearchLoading = true;
    emit serverSearchChanged();
    AppLogger::info(QStringLiteral("media-search"),
                    QStringLiteral("Searching current media server from index %1").arg(requestStartIndex));

    auto* client = clientFor(m_session->server.serviceType);
    if (!client) {
        m_serverSearchLoading = false;
        m_serverSearchHasMore = false;
        emit serverSearchChanged();
        return;
    }

    client->searchVideoItems(*m_session,
                             requestTerm,
                             requestStartIndex,
                             m_serverSearchPageSize,
                             [this, requestTerm, requestStartIndex, generation](ItemResult result) {
        if (generation != m_serverSearchRequestGeneration || requestTerm != m_activeServerSearchTerm) {
            AppLogger::info(QStringLiteral("media-search"), QStringLiteral("Ignoring stale search result page"));
            return;
        }

        m_serverSearchLoading = false;
        if (!result) {
            m_serverSearchHasMore = false;
            emit serverSearchChanged();
            AppLogger::warning(QStringLiteral("media-search"),
                               QStringLiteral("Search failed: %1").arg(displayNetworkError(result.error())));
            setError(displayNetworkError(result.error()));
            return;
        }

        auto items = std::move(*result);
        mergeRecentPlaybackProgress(items);
        const auto count = static_cast<int>(items.size());
        const auto appendedCount = m_serverSearchResults.appendItems(std::move(items));
        m_serverSearchNextStartIndex = requestStartIndex + count;
        m_serverSearchHasMore = count >= m_serverSearchPageSize && appendedCount > 0;
        emit serverSearchChanged();
        AppLogger::info(QStringLiteral("media-search"),
                        QStringLiteral("Fetched %1 search items, appended %2 unique items")
                            .arg(count)
                            .arg(appendedCount));
    });
}

void AppViewModel::resetMediaDirectory(const QString& id, const QString& name)
{
    ++m_mediaDirectoryRequestGeneration;
    const auto changed = m_currentMediaParentId != id || m_currentMediaParentName != name;
    m_currentMediaParentId = id;
    m_currentMediaParentName = name;
    m_nextItemStartIndex = 0;
    m_hasMoreMediaItems = true;
    if (changed) {
        emit currentLibraryChanged();
    }
}

void AppViewModel::clearMediaDirectoryState()
{
    resetMediaDirectory({}, {});
    m_mediaParentHistory.clear();
}

void AppViewModel::loadMediaDirectory(bool resetItems)
{
    if (!m_session || !m_currentLibrary || m_loading) {
        return;
    }

    if (m_currentMediaParentId.isEmpty()) {
        resetMediaDirectory(m_currentLibrary->id, m_currentLibrary->name);
    }

    if (resetItems) {
        m_nextItemStartIndex = 0;
        m_hasMoreMediaItems = true;
        m_items.clear();
        m_selectedItem.reset();
        clearSeriesDetails();
        syncSelectedPeople();
        emit selectedItemChanged();
    } else if (!m_hasMoreMediaItems) {
        return;
    }

    const auto requestParentId = m_currentMediaParentId;
    const auto requestGeneration = ++m_mediaDirectoryRequestGeneration;
    auto* client = clientFor(m_session->server.serviceType);
    setLibraryItemsLoading(true);
    setLoading(true);
    AppLogger::info(QStringLiteral("items"),
                    QStringLiteral("Fetching items for parent %1").arg(requestParentId));
    client->fetchLibraryItems(*m_session, *m_currentLibrary, requestParentId, m_nextItemStartIndex, m_itemPageSize, [this, requestParentId, requestGeneration](ItemResult result) {
        if (requestGeneration != m_mediaDirectoryRequestGeneration || requestParentId != m_currentMediaParentId) {
            AppLogger::info(QStringLiteral("items"), QStringLiteral("Ignoring stale item page for parent %1").arg(requestParentId));
            return;
        }
        setLibraryItemsLoading(false);
        setLoading(false);
        if (!result) {
            AppLogger::warning(QStringLiteral("items"), QStringLiteral("Fetch items failed: %1").arg(displayNetworkError(result.error())));
            setError(displayNetworkError(result.error()));
            return;
        }

        const auto count = static_cast<int>(result->size());
        m_nextItemStartIndex += count;
        const auto appendedCount = m_items.appendItems(std::move(*result));
        m_hasMoreMediaItems = count >= m_itemPageSize && appendedCount > 0;
        AppLogger::info(QStringLiteral("items"),
                        QStringLiteral("Fetched %1 items, appended %2 unique items").arg(count).arg(appendedCount));
        setCurrentView(QStringLiteral("library"));
    });
}

bool AppViewModel::isNavigableMediaFolder(const MediaItem& item) const
{
    return item.folder
        || item.itemType.compare(QStringLiteral("Folder"), Qt::CaseInsensitive) == 0
        || item.itemType.compare(QStringLiteral("BoxSet"), Qt::CaseInsensitive) == 0
        || item.itemType.compare(QStringLiteral("CollectionFolder"), Qt::CaseInsensitive) == 0;
}

void AppViewModel::clearSeriesDetails()
{
    m_seriesTarget.reset();
    const auto wasEpisodeSwitching = m_episodeSwitching;
    ++m_episodeDetailRequestGeneration;
    ++m_seriesRequestGeneration;
    m_selectedSeason.reset();
    m_seriesSeasons.clear();
    m_seriesEpisodes.clear();
    emit selectedSeasonChanged();
    setEpisodeSwitching(false);
    if (wasEpisodeSwitching) {
        setLoading(false);
    }
}

void AppViewModel::loadSeriesSeasons()
{
    if (!m_session || !m_selectedItem || !selectedItemHasSeriesEpisodes()) {
        clearSeriesDetails();
        return;
    }

    auto* client = clientFor(m_session->server.serviceType);
    if (!client) {
        clearSeriesDetails();
        return;
    }

    const auto seriesId = m_selectedItem->seriesId.isEmpty() ? m_selectedItem->id : m_selectedItem->seriesId;
    const auto generation = ++m_seriesRequestGeneration;
    m_seriesTarget.reset();
    m_selectedSeason.reset();
    m_seriesSeasons.clear();
    m_seriesEpisodes.clear();
    emit selectedSeasonChanged();

    AppLogger::info(QStringLiteral("series"), QStringLiteral("Fetching seasons for selected series"));
    client->fetchSeriesSeasons(*m_session,
                               seriesId,
                               [this, generation, seriesId, client](ItemResult result) {
        if (generation != m_seriesRequestGeneration) {
            return;
        }
        if (!result) {
            AppLogger::warning(QStringLiteral("series"), QStringLiteral("Fetch seasons failed: %1").arg(displayNetworkError(result.error())));
            setError(displayNetworkError(result.error()));
            return;
        }

        auto seasons = std::move(*result);
        std::ranges::sort(seasons, [](const MediaItem& left, const MediaItem& right) {
            const auto leftIndex = left.indexNumber.toInt();
            const auto rightIndex = right.indexNumber.toInt();
            if (leftIndex != rightIndex) {
                return leftIndex < rightIndex;
            }
            return left.name.localeAwareCompare(right.name) < 0;
        });
        const auto count = static_cast<int>(seasons.size());
        AppLogger::info(QStringLiteral("series"), QStringLiteral("Fetched %1 seasons").arg(count));
        m_seriesSeasons.setItems(std::move(seasons));
        if (!m_selectedItem || !m_session) return;
        if (!selectedItemIsSeries()) return chooseInitialSeason(*m_selectedItem);
        if (m_selectedItem->played) return chooseInitialSeason({});
        for (int row = 0; row < m_continueItems.count(); ++row) {
            const auto recent = m_continueItems.itemAt(row);
            if (recent && recent->seriesId == seriesId && isEpisodeItem(*recent)
                && !recent->played && recent->playbackPositionTicks > 0) {
                chooseInitialSeason(*recent);
                return;
            }
        }
        client->fetchNextUp(*m_session, seriesId, [this, generation, seriesId](ItemResult next) {
            if (generation != m_seriesRequestGeneration || !selectedItemIsSeries()) return;
            if (!next) AppLogger::warning("series", "NextUp unavailable, using season progress");
            if (next && !next->empty() && !next->front().id.isEmpty() && isEpisodeItem(next->front())
                && (next->front().seriesId.isEmpty() || next->front().seriesId == seriesId))
                chooseInitialSeason(next->front());
            else
                chooseInitialSeason({});
        });
    });
}

void AppViewModel::chooseInitialSeason(const MediaItem& preferred)
{
    int firstRegular = -1;
    int firstUnfinished = -1;
    int match = -1;
    for (int row = 0; row < m_seriesSeasons.count(); ++row) {
        const auto season = m_seriesSeasons.itemAt(row);
        if (!season) continue;
        if ((!preferred.parentId.isEmpty() && preferred.parentId == season->id)
            || (!preferred.parentIndexNumber.isEmpty() && preferred.parentIndexNumber == season->indexNumber)) {
            match = row;
            break;
        }
        if (season->indexNumber == "0") continue;
        if (firstRegular < 0) firstRegular = row;
        if (firstUnfinished < 0 && !season->played && season->unplayedCount != 0) firstUnfinished = row;
    }
    if (match < 0) match = firstUnfinished >= 0 ? firstUnfinished : std::max(0, firstRegular);
    selectSeason(match);
    if (selectedItemIsSeries() && !preferred.id.isEmpty()) {
        m_seriesTarget = preferred;
        applyMissingEpisodeContext(*m_seriesTarget, seriesContextFor(*m_selectedItem));
        emit selectedItemChanged();
    }
}

void AppViewModel::loadSeasonEpisodes(const MediaItem& season)
{
    if (!m_session || !m_selectedItem || !selectedItemHasSeriesEpisodes() || season.id.isEmpty()) {
        m_seriesEpisodes.clear();
        return;
    }

    auto* client = clientFor(m_session->server.serviceType);
    if (!client) {
        m_seriesEpisodes.clear();
        return;
    }

    const auto seriesId = m_selectedItem->seriesId.isEmpty() ? m_selectedItem->id : m_selectedItem->seriesId;
    const auto seasonId = season.id;
    const auto generation = m_seriesRequestGeneration;

    m_seriesEpisodes.clear();
    AppLogger::info(QStringLiteral("series"), QStringLiteral("Fetching episodes for selected season"));
    client->fetchSeasonEpisodes(*m_session, seriesId, seasonId, [this, generation](ItemResult result) {
        if (generation != m_seriesRequestGeneration) {
            return;
        }
        if (!result) {
            AppLogger::warning(QStringLiteral("series"), QStringLiteral("Fetch episodes failed: %1").arg(displayNetworkError(result.error())));
            setError(displayNetworkError(result.error()));
            return;
        }

        auto episodes = std::move(*result);
        std::ranges::sort(episodes, [](const MediaItem& left, const MediaItem& right) {
            const auto leftSeason = left.parentIndexNumber.toInt();
            const auto rightSeason = right.parentIndexNumber.toInt();
            if (leftSeason != rightSeason) {
                return leftSeason < rightSeason;
            }
            const auto leftEpisode = left.indexNumber.toInt();
            const auto rightEpisode = right.indexNumber.toInt();
            if (leftEpisode != rightEpisode) {
                return leftEpisode < rightEpisode;
            }
            return left.name.localeAwareCompare(right.name) < 0;
        });
        AppLogger::info(QStringLiteral("series"), QStringLiteral("Fetched %1 episodes").arg(static_cast<int>(episodes.size())));
        if (selectedItemIsSeries() && !episodes.empty()) {
            auto target = m_seriesTarget ? std::ranges::find(episodes, m_seriesTarget->id, &MediaItem::id) : episodes.end();
            if (!m_seriesTarget || target == episodes.end() || m_seriesTarget->playbackPositionTicks <= 0) {
                const auto partial = std::ranges::find_if(episodes, [](const MediaItem& item) {
                    return !item.played && item.playbackPositionTicks > 0;
                });
                if (partial != episodes.end()) target = partial;
            }
            if (target == episodes.end()) target = std::ranges::find(episodes, false, &MediaItem::played);
            if (target == episodes.end()) target = episodes.begin();
            if (m_seriesTarget && m_seriesTarget->id == target->id) {
                if (target->playbackPositionTicks <= 0 && !target->played)
                    target->playbackPositionTicks = m_seriesTarget->playbackPositionTicks;
                if (target->streams.isEmpty()) {
                    target->streams = m_seriesTarget->streams;
                    target->streamBadges = m_seriesTarget->streamBadges;
                }
            }
            m_seriesTarget = *target;
            applyMissingEpisodeContext(*m_seriesTarget, seriesContextFor(*m_selectedItem));
            m_seriesTarget->parentId = m_selectedSeason->id;
            m_seriesTarget->parentIndexNumber = m_selectedSeason->indexNumber;
            m_seriesTarget->seasonName = m_selectedSeason->name;
        }
        m_seriesEpisodes.setItems(std::move(episodes));
        emit selectedItemChanged();
        // Request stream metadata only for the one episode offered by the play button.
        if (selectedItemIsSeries() && m_seriesTarget && m_seriesTarget->streams.isEmpty() && m_session) {
            clientFor(m_session->server.serviceType)->fetchItemDetails(*m_session, m_seriesTarget->id,
                [this, generation](std::expected<MediaItem, NetworkError> detail) {
                    if (generation != m_seriesRequestGeneration || !selectedItemIsSeries()
                        || !detail || !m_seriesTarget || m_seriesTarget->id != detail->id) return;
                    m_seriesTarget->streamBadges = detail->streamBadges;
                    m_seriesTarget->streams = std::move(detail->streams);
                    if (!detail->peopleList.empty()) m_seriesTarget->peopleList = std::move(detail->peopleList);
                    if (detail->runTimeTicks > 0) m_seriesTarget->runTimeTicks = detail->runTimeTicks;
                    if (detail->playbackPositionTicks > 0) m_seriesTarget->playbackPositionTicks = detail->playbackPositionTicks;
                    emit selectedItemChanged();
                });
        }
    });
}

void AppViewModel::invalidateMediaServerPlaybackRequest()
{
    ++m_mediaServerPlaybackRequestGeneration;
    if (!m_mediaServerPlaybackRequestPending) return;
    m_mediaServerPlaybackRequestPending = false;
    // Only the owner of the outstanding playback request may release its
    // loading/foreground reservation. Late callbacks must not touch either.
    setLoading(false);
    setForegroundPlaybackActive(false);
}

void AppViewModel::clearCurrentPlayback(double stopPositionSeconds)
{
    invalidateMediaServerPlaybackRequest();
    setIptvStreamMenuVisible(false);
    ++m_iptvPlaybackGeneration;
    m_iptvStartupTimer.stop();
    m_iptvFailurePending = false;
    m_iptvLastPlaybackError.clear();
    m_currentIptvSourceUrl.clear();
    m_currentIptvSelectionId.clear();
    m_attemptedIptvStreams.clear();
    ++m_encryptedHlsPrepareGeneration;
    if (m_encryptedHlsPreparing) {
        m_encryptedHlsPreparing = false;
        setLoading(false);
    }
    m_webDav.setPlaybackPreparing(false);
    if (stopPositionSeconds >= 0.0) {
        reportPlaybackStopped(stopPositionSeconds);
    } else {
        finishGlobalPlaybackHistory(m_currentPlaybackPositionSeconds, false);
        finishPlaybackUsageTracking();
    }
    m_currentPlaybackUrl = QUrl();
    m_currentLocalPlaybackPath.clear();
    m_currentIptvChannelId.clear();
    m_currentMediaSourceId.clear();
    m_currentPlaySessionId.clear();
    m_currentPlaybackSubtitleStreamIndex = -1;
    m_playbackHttpUsername.clear();
    m_playbackHttpPassword.clear();
    m_playbackAllowInsecureTls = false;
    if (!m_webDavPlaybackStreamId.isEmpty()) {
        m_webDavPlaybackProxy.revoke(m_webDavPlaybackStreamId);
        m_webDavPlaybackStreamId.clear();
    }
    if (!m_encryptedHlsPlaybackSessionId.isEmpty()) {
        m_encryptedHlsPlaybackProxy.revoke(m_encryptedHlsPlaybackSessionId);
        m_encryptedHlsPlaybackSessionId.clear();
    }
    m_currentPlaybackStartSeconds = 0.0;
    m_currentPlaybackPositionSeconds = 0.0;
    m_currentPlaybackDurationSeconds = 0.0;
    m_currentPlaybackHistoryId.clear();
    m_lastHistoryPersistedPositionSeconds = -1.0;
    m_lastHistoryPersistedAt = {};
    m_lastPlaybackReportSeconds = -1.0;
    m_playbackStartedReported = false;
    m_playbackOrigin = PlaybackOrigin::None;
    m_navidrome.setPlayingSong({});
    const auto audioStateChanged = m_webDavAudioPlaybackActive || m_webDavAudioCurrentIndex >= 0;
    m_webDavAudioPlaybackActive = false;
    m_webDavAudioCurrentIndex = -1;
    if (audioStateChanged) {
        QTimer::singleShot(0, this, [this]() {
            emit webDavAudioPlaybackChanged();
        });
    }
    setForegroundPlaybackActive(false);
}

void AppViewModel::syncSelectedPeople()
{
    if (m_selectedItem) {
        m_selectedPeople.setPeople(m_selectedItem->peopleList);
    } else {
        m_selectedPeople.clear();
    }
}

void AppViewModel::openLibrary(int row)
{
    if (!m_session) {
        return;
    }

    // A quiet background home revalidation still belongs to the previous
    // session's server; rebuilding a new server's rails would drop the new
    // session's first-page items.
    m_homeCacheWarmTimer.stop();
    m_homeCacheRefreshing = false;

    const auto library = m_libraries.libraryAt(row);
    if (!library) {
        return;
    }

    m_currentLibrary = *library;
    clearMediaDirectoryState();
    resetMediaDirectory(library->id, library->name);
    m_selectedItem.reset();
    clearSeriesDetails();
    syncSelectedPeople();
    clearCurrentPlayback();
    m_items.clear();
    m_nextItemStartIndex = 0;
    emit currentLibraryChanged();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("library"));
    loadMediaDirectory(false);
}

void AppViewModel::openContinueItem(int row)
{
    const auto item = m_continueItems.itemAt(row);
    if (!item) {
        return;
    }

    m_detailsReturnToSearch = false;
    m_selectedItem = *item;
    clearSeriesDetails();
    syncSelectedPeople();
    clearCurrentPlayback();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("details"));

    if (!m_session) {
        return;
    }
    const auto resumePositionTicks = item->playbackPositionTicks;
    const auto resumePlayedPercentage = item->playedPercentage;
    auto* client = clientFor(m_session->server.serviceType);
    setLoading(true);
    const auto generation = ++m_episodeDetailRequestGeneration;
    client->fetchItemDetails(*m_session,
                             item->id,
                             [this, generation, resumePositionTicks, resumePlayedPercentage](std::expected<MediaItem, NetworkError> result) {
        if (generation != m_episodeDetailRequestGeneration) return;
        setLoading(false);
        if (!result) {
            setError(displayNetworkError(result.error()));
            return;
        }
        if (result->playbackPositionTicks <= 0 && resumePositionTicks > 0) {
            result->playbackPositionTicks = resumePositionTicks;
        }
        if (result->playedPercentage <= 0.0 && resumePlayedPercentage > 0.0) {
            result->playedPercentage = resumePlayedPercentage;
        }
        m_selectedItem = std::move(*result);
        syncSelectedPeople();
        emit selectedItemChanged();
        if (selectedItemHasSeriesEpisodes()) {
            loadSeriesSeasons();
        } else {
            clearSeriesDetails();
        }
    });
}

void AppViewModel::openRecommendedItem(int row)
{
    const auto item = m_recommendedItems.itemAt(row);
    if (!item) {
        return;
    }
    openMediaItemDetails(*item, false);
}

void AppViewModel::openItem(int row)
{
    const auto item = m_items.itemAt(row);
    if (!item) {
        return;
    }

    if (isNavigableMediaFolder(*item)) {
        m_mediaParentHistory.emplace_back(m_currentMediaParentId, m_currentMediaParentName);
        resetMediaDirectory(item->id, item->name);
        loadMediaDirectory(true);
        return;
    }

    openMediaItemDetails(*item, false);
}

void AppViewModel::openMediaItemDetails(const MediaItem& item, bool returnToSearch)
{
    m_detailsReturnToSearch = returnToSearch;
    m_selectedItem = item;
    clearSeriesDetails();
    syncSelectedPeople();
    clearCurrentPlayback();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("details"));

    if (!m_session) {
        return;
    }
    auto* client = clientFor(m_session->server.serviceType);
    setLoading(true);
    const auto generation = ++m_episodeDetailRequestGeneration;
    client->fetchItemDetails(*m_session, item.id, [this, generation](std::expected<MediaItem, NetworkError> result) {
        if (generation != m_episodeDetailRequestGeneration) return;
        setLoading(false);
        if (!result) {
            setError(displayNetworkError(result.error()));
            return;
        }
        m_selectedItem = std::move(*result);
        syncSelectedPeople();
        emit selectedItemChanged();
        if (selectedItemHasSeriesEpisodes()) {
            loadSeriesSeasons();
        } else {
            clearSeriesDetails();
        }
    });
}

void AppViewModel::selectSeason(int row)
{
    const auto season = m_seriesSeasons.itemAt(row);
    if (!season) {
        return;
    }

    ++m_seriesRequestGeneration;
    m_seriesTarget.reset();
    m_selectedSeason = *season;
    emit selectedSeasonChanged();
    loadSeasonEpisodes(*season);
    emit selectedItemChanged();
}

void AppViewModel::openEpisode(int row)
{
    const auto item = m_seriesEpisodes.itemAt(row);
    if (!item) {
        return;
    }

    auto episodeContext = *item;
    if (m_selectedItem) {
        applyMissingEpisodeContext(episodeContext, seriesContextFor(*m_selectedItem));
    }
    if (m_selectedSeason) {
        episodeContext.parentId = m_selectedSeason->id;
        episodeContext.parentIndexNumber = m_selectedSeason->indexNumber;
        episodeContext.seasonName = m_selectedSeason->name;
    }

    const auto generation = ++m_episodeDetailRequestGeneration;
    if (m_session) {
        setEpisodeSwitching(true);
        setLoading(true);
    }
    m_selectedItem = episodeContext;
    clearCurrentPlayback();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("details"));

    if (!m_session) {
        syncSelectedPeople();
        return;
    }
    auto* client = clientFor(m_session->server.serviceType);
    client->fetchItemDetails(*m_session, episodeContext.id, [this, episodeContext, generation](std::expected<MediaItem, NetworkError> result) {
        if (generation != m_episodeDetailRequestGeneration) {
            return;
        }
        if (!result) {
            syncSelectedPeople();
            setEpisodeSwitching(false);
            setLoading(false);
            setError(displayNetworkError(result.error()));
            return;
        }
        auto detail = std::move(*result);
        applyMissingEpisodeContext(detail, episodeContext);
        m_selectedItem = std::move(detail);
        syncSelectedPeople();
        emit selectedItemChanged();
        setEpisodeSwitching(false);
        setLoading(false);
        if (!selectedItemHasSeriesEpisodes()) {
            clearSeriesDetails();
        }
    });
}

void AppViewModel::toggleFavorite()
{
    toggleItemFlag(UserItemFlag::Favorite);
}

void AppViewModel::togglePlayed()
{
    toggleItemFlag(UserItemFlag::Played);
}

void AppViewModel::toggleItemFlag(UserItemFlag flag)
{
    if (!m_session || !m_selectedItem || m_loading || m_currentView != "details"
        || m_flagRequestGeneration == m_episodeDetailRequestGeneration) return;
    auto* client = clientFor(m_session->server.serviceType);
    if (!client) return;
    const auto id = m_selectedItem->id;
    const auto generation = m_episodeDetailRequestGeneration;
    const bool enabled = flag == UserItemFlag::Favorite ? !m_selectedItem->favorite : !m_selectedItem->played;
    m_flagRequestGeneration = generation;
    clearError();
    emit selectedItemChanged();
    client->setItemFlag(*m_session, id, flag, enabled, [this, generation, flag, id](std::expected<bool, NetworkError> result) {
        if (generation != m_episodeDetailRequestGeneration || !m_selectedItem || m_selectedItem->id != id) return;
        m_flagRequestGeneration = -1;
        if (!result) {
            AppLogger::warning("details", "User item update failed");
            setError(displayNetworkError(result.error()));
        } else if (flag == UserItemFlag::Favorite) {
            m_selectedItem->favorite = *result;
        } else {
            m_selectedItem->played = *result;
            m_selectedItem->playedPercentage = *result ? 100.0 : 0.0;
            m_selectedItem->playbackPositionTicks = 0;
            m_recentPlaybackProgress.remove(id);
            for (auto* model : {&m_items, &m_seriesEpisodes, &m_serverSearchResults, &m_continueItems, &m_recommendedItems})
                model->updatePlaybackProgress(id, 0, m_selectedItem->playedPercentage, *result);
            if (selectedItemIsSeries()) {
                m_selectedItem->unplayedCount = *result ? 0 : m_selectedItem->episodeCount;
                for (int row = 0; row < m_continueItems.count(); ++row) {
                    const auto episode = m_continueItems.itemAt(row);
                    if (episode && episode->seriesId == id) {
                        m_recentPlaybackProgress.remove(episode->id);
                        m_continueItems.updatePlaybackProgress(episode->id, 0, m_selectedItem->playedPercentage, *result);
                    }
                }
                loadSeriesSeasons();
            }
            refreshContinueWatching(true);
        }
        emit selectedItemChanged();
    });
}

void AppViewModel::playSelectedItem()
{
    playDetailTarget(false);
}

void AppViewModel::restartSelectedItem()
{
    playDetailTarget(true);
}

void AppViewModel::playDetailTarget(bool restart)
{
    if (!m_session || !m_selectedItem) {
        setError(QStringLiteral("Select a playable media item first"));
        return;
    }
    if (selectedItemIsSeries() && !m_seriesTarget) {
        setError(QStringLiteral("Select an episode to play"));
        return;
    }
    if (m_flagRequestGeneration == m_episodeDetailRequestGeneration) return;

    auto* client = clientFor(m_session->server.serviceType);
    if (!client) {
        setError(QStringLiteral("Unsupported server type"));
        return;
    }

    invalidateMediaServerPlaybackRequest();
    const auto generation = m_mediaServerPlaybackRequestGeneration;
    const auto detailId = m_selectedItem->id;
    auto target = selectedItemIsSeries() ? *m_seriesTarget : *m_selectedItem;
    if (restart || (target.runTimeTicks > 0 && target.playbackPositionTicks >= target.runTimeTicks)) {
        target.playbackPositionTicks = 0;
        target.playedPercentage = 0;
    }
    const auto playbackServer = m_session->server;
    const auto userId = m_session->userId;
    m_mediaServerPlaybackRequestPending = true;
    clearError();
    setForegroundPlaybackActive(true);
    setLoading(true);
    AppLogger::info(QStringLiteral("player"), QStringLiteral("Fetching playback info for selected media item"));
    client->fetchPlaybackUrl(*m_session,
                             target,
                             [this, generation, detailId, target, playbackServer, userId](PlaybackUrlResult result) {
        if (generation != m_mediaServerPlaybackRequestGeneration || !m_session || !m_selectedItem
            || m_session->server.id != playbackServer.id || m_session->userId != userId
            || m_selectedItem->id != detailId) {
            return;
        }
        m_mediaServerPlaybackRequestPending = false;
        setLoading(false);
        if (!result) {
            setForegroundPlaybackActive(false);
            const auto message = displayNetworkError(result.error());
            AppLogger::warning(QStringLiteral("player"), QStringLiteral("Fetch playback URL failed for %1: %2").arg(target.name, message));
            setError(message);
            return;
        }

        auto playbackUrl = result->url;
        if (playbackUrl.scheme() == QStringLiteral("https")
            && (playbackServer.serviceType == ServiceType::Emby || playbackServer.trustSelfSignedCertificate)) {
            auto proxyServer = playbackServer;
            // The media stream carries api_key; the login name is not HTTP
            // Basic authentication and must not be forwarded on a challenge.
            proxyServer.username.clear();
            playbackUrl = m_webDavPlaybackProxy.streamUrlFor(proxyServer, {}, result->url);
            if (playbackUrl == result->url) {
                setForegroundPlaybackActive(false);
                setError(QStringLiteral("Unable to start the validated HTTPS playback proxy"));
                return;
            }
            if (!m_webDavPlaybackStreamId.isEmpty()) m_webDavPlaybackProxy.revoke(m_webDavPlaybackStreamId);
            m_webDavPlaybackStreamId = playbackUrl.path().section(QLatin1Char('/'), 1, 1);
            AppLogger::info(QStringLiteral("player"), QStringLiteral("Media server playback is using the validated HTTPS proxy"));
        }
        if (selectedItemIsSeries() || m_selectedItem->playbackPositionTicks != target.playbackPositionTicks) {
            m_selectedItem = target;
            syncSelectedPeople();
            emit selectedItemChanged();
        }
        m_currentPlaybackUrl = playbackUrl;
        m_playbackOrigin = PlaybackOrigin::MediaServer;
        m_currentIptvChannelId.clear();
        m_currentMediaSourceId = result->mediaSourceId;
        m_currentPlaySessionId = result->playSessionId;
        m_currentPlaybackSubtitleStreamIndex = result->subtitleStreamIndex;
        m_playbackHttpUsername.clear();
        m_playbackHttpPassword.clear();
        m_playbackAllowInsecureTls = false;
        m_currentPlaybackStartSeconds = result->startSeconds;
        m_lastPlaybackReportSeconds = -1.0;
        m_playbackStartedReported = false;
        AppLogger::info(QStringLiteral("player"), QStringLiteral("Opening player for selected media item"));
        setCurrentView(QStringLiteral("player"));
        emit playbackChanged();
    });
}

void AppViewModel::recordGlobalPlaybackStarted()
{
    if (!m_currentPlaybackHistoryId.isEmpty() || m_playbackOrigin == PlaybackOrigin::None ||
        !m_selectedItem || m_currentPlaybackUrl.isEmpty()) {
        return;
    }
    if (m_playbackOrigin == PlaybackOrigin::Local && m_selectedItem->id == QStringLiteral("local-verification")) {
        return;
    }

    PlaybackHistoryItem historyItem;
    historyItem.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    historyItem.title = m_selectedItem->name.trimmed();
    historyItem.subtitle = m_selectedItem->itemType.trimmed();
    historyItem.positionSeconds = std::max<qint64>(0, static_cast<qint64>(m_currentPlaybackStartSeconds));
    historyItem.durationSeconds = m_selectedItem->runTimeTicks > 0
        ? m_selectedItem->runTimeTicks / playbackTicksPerSecond
        : std::max<qint64>(0, static_cast<qint64>(m_currentPlaybackDurationSeconds));
    const auto localNow = QDateTime::currentDateTime();
    historyItem.playedDate = localNow.date();
    historyItem.playedAt = localNow.toUTC();
    historyItem.updatedAt = historyItem.playedAt;

    switch (m_playbackOrigin) {
    case PlaybackOrigin::MediaServer:
        if (!m_session || m_selectedItem->id.isEmpty()) {
            return;
        }
        historyItem.source = m_session->server.serviceType == ServiceType::Jellyfin
            ? PlaybackHistorySource::Jellyfin
            : PlaybackHistorySource::Emby;
        historyItem.serviceId = m_session->server.id;
        historyItem.serviceName = m_session->server.name;
        historyItem.replayTarget = m_selectedItem->id;
        historyItem.privacyMode = m_privacyMode || m_session->server.privateMode;
        if (!m_selectedItem->seriesName.isEmpty()) {
            historyItem.subtitle = m_selectedItem->seriesName;
            const auto seasonEpisode = selectedItemSeasonEpisode();
            if (!seasonEpisode.isEmpty()) {
                historyItem.subtitle += QStringLiteral(" · ") + seasonEpisode;
            }
        }
        break;
    case PlaybackOrigin::Iptv:
        if (!m_currentIptvCard || m_currentIptvChannelId.isEmpty()) {
            return;
        }
        historyItem.source = PlaybackHistorySource::Iptv;
        historyItem.serviceId = m_currentIptvCard->server.id;
        historyItem.serviceName = m_currentIptvCard->server.name;
        historyItem.replayTarget = m_currentIptvChannelId;
        historyItem.subtitle = m_selectedItem->genres.isEmpty() ? QStringLiteral("IPTV") : m_selectedItem->genres;
        historyItem.privacyMode = m_privacyMode || m_currentIptvCard->server.privateMode;
        break;
    case PlaybackOrigin::WebDav:
        if (!m_currentWebDavCard || m_selectedItem->id.isEmpty()) {
            return;
        }
        historyItem.source = PlaybackHistorySource::WebDav;
        historyItem.serviceId = m_currentWebDavCard->server.id;
        historyItem.serviceName = m_currentWebDavCard->server.name;
        historyItem.replayTarget = m_selectedItem->id;
        historyItem.privacyMode = m_privacyMode || m_currentWebDavCard->server.privateMode;
        break;
    case PlaybackOrigin::Local:
        historyItem.source = PlaybackHistorySource::Local;
        historyItem.serviceName = trText(QStringLiteral("local.title"));
        historyItem.replayTarget = m_currentLocalPlaybackPath;
        historyItem.privacyMode = m_privacyMode;
        break;
    case PlaybackOrigin::Link:
        historyItem.source = PlaybackHistorySource::Link;
        historyItem.serviceId = QStringLiteral("builtin-link-playback");
        historyItem.serviceName = trText(QStringLiteral("link.title"));
        historyItem.replayTarget = m_currentPlaybackUrl.toString(QUrl::FullyEncoded);
        historyItem.privacyMode = m_privacyMode;
        break;
    case PlaybackOrigin::Navidrome: // Signed URLs are session-only, never persist a replay target.
    case PlaybackOrigin::None:
        return;
    }

    if (historyItem.title.isEmpty() || historyItem.replayTarget.isEmpty()) {
        return;
    }
    if (auto result = m_repository.savePlaybackHistory(historyItem); !result) {
        AppLogger::warning(QStringLiteral("global-history"),
                           QStringLiteral("Save playback history failed: %1").arg(result.error()));
        return;
    }

    m_currentPlaybackHistoryId = historyItem.id;
    m_currentPlaybackPositionSeconds = m_currentPlaybackStartSeconds;
    m_lastHistoryPersistedPositionSeconds = m_currentPlaybackStartSeconds;
    m_lastHistoryPersistedAt = historyItem.updatedAt;
    if (historyItem.source == PlaybackHistorySource::Link) {
        recordLinkPlaybackHistory(historyItem.id, m_currentPlaybackUrl, historyItem.playedAt);
    }
    if (m_currentView == QStringLiteral("globalHistory")) {
        refreshGlobalHistory();
    }
    AppLogger::info(QStringLiteral("global-history"),
                    QStringLiteral("Recorded playback start for %1").arg(playbackHistorySourceToString(historyItem.source)));
}

void AppViewModel::updateGlobalPlaybackProgress(double positionSeconds,
                                                double durationSeconds,
                                                bool forceUpdate,
                                                bool completed)
{
    m_currentPlaybackPositionSeconds = std::max(0.0, positionSeconds);
    if (durationSeconds > 0.0) {
        m_currentPlaybackDurationSeconds = durationSeconds;
    }
    if (m_currentPlaybackHistoryId.isEmpty()) {
        return;
    }

    const auto now = QDateTime::currentDateTimeUtc();
    const auto positionDelta = std::abs(m_currentPlaybackPositionSeconds - m_lastHistoryPersistedPositionSeconds);
    const auto elapsedMs = m_lastHistoryPersistedAt.isValid() ? m_lastHistoryPersistedAt.msecsTo(now) : 0;
    if (!forceUpdate && positionDelta < 10.0 && elapsedMs < 15000) {
        return;
    }

    const auto position = static_cast<qint64>(m_currentPlaybackPositionSeconds);
    const auto duration = static_cast<qint64>(std::max(0.0, m_currentPlaybackDurationSeconds));
    const auto effectivelyCompleted = completed || (duration > 0 && position >= static_cast<qint64>(duration * 0.97));
    if (m_playbackOrigin == PlaybackOrigin::WebDav) {
        recordWebDavPlaybackProgress(m_currentPlaybackPositionSeconds,
                                     m_currentPlaybackDurationSeconds,
                                     effectivelyCompleted);
    }
    if (auto result = m_repository.updatePlaybackHistoryProgress(m_currentPlaybackHistoryId,
                                                                 position,
                                                                 duration,
                                                                 effectivelyCompleted,
                                                                 now);
        !result) {
        AppLogger::warning(QStringLiteral("global-history"),
                           QStringLiteral("Update playback history failed: %1").arg(result.error()));
        return;
    }
    m_lastHistoryPersistedPositionSeconds = m_currentPlaybackPositionSeconds;
    m_lastHistoryPersistedAt = now;
}

void AppViewModel::finishGlobalPlaybackHistory(double positionSeconds, bool completed)
{
    if (m_currentPlaybackHistoryId.isEmpty()) {
        return;
    }
    updateGlobalPlaybackProgress(positionSeconds, m_currentPlaybackDurationSeconds, true, completed);
    m_currentPlaybackHistoryId.clear();
    m_lastHistoryPersistedPositionSeconds = -1.0;
    m_lastHistoryPersistedAt = {};
}

void AppViewModel::reportPlaybackStarted()
{
    m_iptvStartupTimer.stop();
    if (m_playbackOrigin == PlaybackOrigin::None) {
        return;
    }
    recordGlobalPlaybackStarted();
    beginPlaybackUsageTracking();
    if (m_playbackOrigin != PlaybackOrigin::MediaServer || !m_session || !m_selectedItem || m_playbackStartedReported) {
        return;
    }
    auto* client = clientFor(m_session->server.serviceType);
    if (!client) {
        return;
    }

    const PlaybackReport report {
        .itemId = m_selectedItem->id,
        .mediaSourceId = m_currentMediaSourceId,
        .playSessionId = m_currentPlaySessionId,
        .positionTicks = std::max<qint64>(0, m_selectedItem->playbackPositionTicks),
        .paused = false,
    };
    client->reportPlaybackStart(*m_session, report);
    m_playbackStartedReported = true;
    AppLogger::info(QStringLiteral("player"), QStringLiteral("Reported playback start"));
}

void AppViewModel::reportPlaybackProgress(double positionSeconds, double durationSeconds, bool paused)
{
    if (m_playbackOrigin == PlaybackOrigin::None) {
        return;
    }
    if (m_currentPlaybackHistoryId.isEmpty() && (durationSeconds > 0.0 || positionSeconds > 0.0)) {
        recordGlobalPlaybackStarted();
    }
    updateGlobalPlaybackProgress(positionSeconds, durationSeconds, paused);
    if (!m_playbackUsageActive) {
        beginPlaybackUsageTracking();
    }
    if (m_playbackUsageActive) {
        recordPlaybackUsageUntilNow();
        m_playbackUsagePaused = paused;
    }

    if (m_playbackOrigin != PlaybackOrigin::MediaServer || !m_session || !m_selectedItem || !m_playbackStartedReported) {
        return;
    }
    if (positionSeconds < 0 || (!paused && m_lastPlaybackReportSeconds >= 0 && std::abs(positionSeconds - m_lastPlaybackReportSeconds) < 10.0)) {
        return;
    }

    auto* client = clientFor(m_session->server.serviceType);
    if (!client) {
        return;
    }

    const auto ticks = static_cast<qint64>(std::max(0.0, positionSeconds) * static_cast<double>(playbackTicksPerSecond));
    const PlaybackReport report {
        .itemId = m_selectedItem->id,
        .mediaSourceId = m_currentMediaSourceId,
        .playSessionId = m_currentPlaySessionId,
        .positionTicks = ticks,
        .paused = paused,
    };
    client->reportPlaybackProgress(*m_session, report);
    applyReportedPlaybackProgress(report.itemId, report.positionTicks);
    m_lastPlaybackReportSeconds = positionSeconds;
}

void AppViewModel::reportPlaybackStopped(double positionSeconds)
{
    finishGlobalPlaybackHistory(positionSeconds, false);
    finishPlaybackUsageTracking();
    if (m_playbackOrigin != PlaybackOrigin::MediaServer || !m_session || !m_selectedItem || !m_playbackStartedReported) {
        return;
    }

    auto* client = clientFor(m_session->server.serviceType);
    if (!client) {
        return;
    }

    const auto ticks = static_cast<qint64>(std::max(0.0, positionSeconds) * static_cast<double>(playbackTicksPerSecond));
    const PlaybackReport report {
        .itemId = m_selectedItem->id,
        .mediaSourceId = m_currentMediaSourceId,
        .playSessionId = m_currentPlaySessionId,
        .positionTicks = ticks,
        .paused = false,
    };
    client->reportPlaybackStopped(*m_session, report);
    applyReportedPlaybackProgress(report.itemId, report.positionTicks);
    m_playbackStartedReported = false;
    m_lastPlaybackReportSeconds = -1.0;
    QTimer::singleShot(continueRefreshAfterStopMs, this, [this] {
        if (m_session) {
            refreshContinueWatching();
        }
    });
    AppLogger::info(QStringLiteral("player"), QStringLiteral("Reported playback stop"));
}

void AppViewModel::reportPlaybackEnded(double positionSeconds, bool reachedEnd, bool failed)
{
    finishGlobalPlaybackHistory(positionSeconds, reachedEnd && !failed);
    reportPlaybackStopped(positionSeconds);
    if (iptvPlaybackActive()) {
        m_iptvStartupTimer.stop();
        if (failed) retryIptvPlayback();
    }
}

void AppViewModel::reportPlaybackError(const QString& message)
{
    const auto normalized = message.trimmed();
    if (normalized.isEmpty()) {
        return;
    }

    AppLogger::warning(QStringLiteral("player"), normalized);
    if (iptvPlaybackActive() && m_currentView == QStringLiteral("player") &&
        normalized.startsWith(QStringLiteral("Playback failed:"))) {
        m_iptvLastPlaybackError = normalized;
        return; // END_FILE drives bounded failover; avoid a modal error for each attempt.
    }
    setError(normalized);
}

void AppViewModel::closePlayerToDetails()
{
    const auto playbackOrigin = m_playbackOrigin;
    const auto hasLocalDirectory = m_currentLocalMediaRoot.has_value();
    clearCurrentPlayback();
    emit playbackChanged();
    if (playbackOrigin == PlaybackOrigin::Navidrome) {
        setCurrentView("navidrome");
        return;
    }
    if (playbackOrigin == PlaybackOrigin::Local) {
        setCurrentView(hasLocalDirectory ? QStringLiteral("local") : QStringLiteral("services"));
        return;
    }
    if (playbackOrigin == PlaybackOrigin::Link) {
        setCurrentView(QStringLiteral("link"));
        return;
    }
    if (m_currentWebDavCard) {
        setCurrentView(QStringLiteral("webdav"));
        if (m_webDavItems.count() == 0) {
            const auto directoryUrl = m_webDavCurrentUrl.isEmpty()
                ? ensureDirectoryUrl(QUrl(m_currentWebDavCard->server.baseUrl))
                : m_webDavCurrentUrl;
            loadWebDavDirectory(directoryUrl);
        }
        return;
    }
    if (m_currentIptvCard) {
        setCurrentView(QStringLiteral("iptv"));
        return;
    }
    setCurrentView(m_selectedItem ? QStringLiteral("details") : QStringLiteral("home"));
}

void AppViewModel::loadMoreItems()
{
    loadMediaDirectory(false);
}

void AppViewModel::clearError()
{
    if (m_errorMessage.isEmpty()) {
        return;
    }
    m_errorMessage.clear();
    m_errorPresentation = {};
    emit errorMessageChanged();
}

void AppViewModel::copyCurrentErrorDetails()
{
    if (m_errorPresentation.details.isEmpty() || !QGuiApplication::clipboard()) {
        return;
    }
    QGuiApplication::clipboard()->setText(m_errorPresentation.details);
}

void AppViewModel::openLocalPlaybackForVerification(const QUrl& url)
{
    if (url.isEmpty()) {
        return;
    }

    clearError();
    clearCurrentPlayback();
    setForegroundPlaybackActive(true);
    m_playbackOrigin = PlaybackOrigin::Local;
    m_currentPlaybackUrl = url;
    m_currentIptvChannelId.clear();
    m_currentMediaSourceId.clear();
    m_currentPlaySessionId.clear();
    m_currentPlaybackStartSeconds = 0.0;
    m_lastPlaybackReportSeconds = -1.0;
    m_playbackStartedReported = false;

    MediaItem item;
    item.id = QStringLiteral("local-verification");
    item.name = QStringLiteral("Local Playback Verification");
    item.itemType = QStringLiteral("Video");
    m_selectedItem = std::move(item);
    clearSeriesDetails();
    syncSelectedPeople();
    emit selectedItemChanged();
    emit playbackChanged();
    setCurrentView(QStringLiteral("player"));
    AppLogger::info(QStringLiteral("player"), QStringLiteral("Opening local playback verification media"));
}

MediaServiceClient* AppViewModel::clientFor(ServiceType type)
{
    switch (type) {
    case ServiceType::Emby:
        return &m_embyClient;
    case ServiceType::Jellyfin:
        return &m_jellyfinClient;
    case ServiceType::IPTV:
        return nullptr;
    case ServiceType::WebDAV:
        return nullptr;
    case ServiceType::SMB:
    case ServiceType::Navidrome:
        return nullptr;
    case ServiceType::Local:
    case ServiceType::Link:
        return nullptr;
    }
    return nullptr;
}

ServerConfig AppViewModel::makeServerConfig() const
{
    const auto privateMode = m_pendingServiceCard ? m_pendingServiceCard->server.privateMode : m_privacyMode;
    if (m_serviceType == ServiceType::IPTV) {
        const QFileInfo fileInfo(m_iptvFilePath);
        const auto sourcePath = fileInfo.exists() ? fileInfo.absoluteFilePath() : m_iptvFilePath.trimmed();
        const auto name = m_serverName.trimmed().isEmpty()
            ? (fileInfo.completeBaseName().isEmpty() ? QStringLiteral("IPTV") : fileInfo.completeBaseName())
            : m_serverName.trimmed();
        const auto serviceId = m_pendingServiceCard
                && m_pendingServiceCard->server.serviceType == ServiceType::IPTV
            ? m_pendingServiceCard->server.id
            : iptvServiceIdFor(sourcePath);
        return ServerConfig {
            .id = serviceId,
            .name = name,
            .baseUrl = sourcePath,
            .username = QStringLiteral(""),
            .serviceType = ServiceType::IPTV,
            .trustSelfSignedCertificate = false,
            .autoLogin = true,
            .privateMode = privateMode,
        };
    }
    if (m_serviceType == ServiceType::WebDAV) {
        const auto endpoint = ensureDirectoryUrl(QUrl(m_serverUrl.trimmed())).toString();
        const auto user = m_username.trimmed();
        return ServerConfig {
            .id = cardIdFor(endpoint, m_serviceType, user),
            .name = m_serverName.trimmed().isEmpty() ? QUrl(endpoint).host() : m_serverName.trimmed(),
            .baseUrl = endpoint,
            .username = user,
            .serviceType = m_serviceType,
            .trustSelfSignedCertificate = m_trustSelfSignedCertificate,
            .autoLogin = m_autoLogin,
            .privateMode = privateMode,
        };
    }

    const auto baseUrl = m_serverUrl.trimmed();
    const auto user = m_username.trimmed();
    return ServerConfig {
        .id = cardIdFor(baseUrl, m_serviceType, user),
        .name = m_serverName.trimmed().isEmpty() ? QUrl(baseUrl).host() : m_serverName.trimmed(),
        .baseUrl = baseUrl,
        .username = user,
        .serviceType = m_serviceType,
        .trustSelfSignedCertificate = m_trustSelfSignedCertificate,
        .autoLogin = m_autoLogin,
        .privateMode = privateMode,
    };
}

void AppViewModel::refreshServiceCards()
{
    // Locking privacy takes effect before an in-flight read can finish.
    // Ordinary cards stay visible while the background snapshot refreshes.
    if (!m_privacyMode) {
        for (auto* model : {&m_services, &m_scheduledEmbySources}) {
            std::vector<ServiceCard> visible;
            bool removed = false;
            for (int row = 0; row < model->count(); ++row) {
                const auto card = model->cardAt(row);
                if (card->server.privateMode) removed = true;
                else visible.push_back(*card);
            }
            if (removed) model->setCards(std::move(visible));
        }
        if (m_m3u8sWebDavCard && m_m3u8sWebDavCard->server.privateMode) {
            m_m3u8sWebDavCard.reset();
            m_m3u8sWebDavPassword.clear();
            emit m3u8sWebDavPickerChanged();
        }
    }
    m_serviceCardLoader.refresh();
}

void AppViewModel::applyServiceCards(const std::vector<ServiceCard>& cards)
{
    std::vector<ServiceCard> visible, sources;
    for (const auto& card : cards) {
        if (!m_privacyMode && card.server.privateMode) continue;
        visible.push_back(card);
        if (card.server.serviceType == ServiceType::Emby && card.hasSession) sources.push_back(card);
    }
    m_privacyCards.setCards(cards);
    m_scheduledEmbySources.setCards(std::move(sources));
    m_services.setCards(std::move(visible));
    const auto previousTarget = std::exchange(m_m3u8sWebDavCard, std::nullopt);
    if (!m_m3u8sWebDavServiceId.isEmpty()) {
        for (int row = 0; row < m_services.count(); ++row) {
            const auto card = m_services.cardAt(row);
            if (card && card->server.id == m_m3u8sWebDavServiceId && card->server.serviceType == ServiceType::WebDAV) {
                m_m3u8sWebDavCard = *card;
                break;
            }
        }
    }
    if (!m3u8sPackaging() || !m_m3u8sWebDavCard || !previousTarget
        || previousTarget->server.id != m_m3u8sWebDavCard->server.id) {
        m_m3u8sWebDavPassword.clear();
    }
    emit m3u8sWebDavPickerChanged();
    emit tsslBackupChanged();
}

void AppViewModel::refreshLocalMediaRoots()
{
    const auto generation = ++m_localMediaRootsRequestGeneration;
    auto* watcher = new QFutureWatcher<std::expected<std::vector<LocalMediaRoot>, QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation]() mutable {
        auto result = watcher->future().takeResult();
        watcher->deleteLater();
        if (generation != m_localMediaRootsRequestGeneration) {
            return;
        }
        if (!result) {
            setError(result.error());
            return;
        }
        auto roots = std::move(*result);
        for (auto& root : roots) {
            root.available = true;
        }
        m_localMediaRoots.setRoots(std::move(roots));
    });
    watcher->setFuture(QtConcurrent::run([path = m_databasePathOverride]() {
        SessionRepository repository(serviceActivationConnectionName(), path);
        return repository.loadLocalMediaRoots();
    }));
}

void AppViewModel::loadLocalMediaDirectory(const QString& path)
{
    if (!m_currentLocalMediaRoot) {
        setError(trText(QStringLiteral("local.folderUnavailable")));
        return;
    }

    const auto root = *m_currentLocalMediaRoot;
    const bool openingRoot = m_localMediaCurrentPath.isEmpty();
    const auto requestGeneration = ++m_localMediaRequestGeneration;
    if (!m_localMediaLoading) {
        m_localMediaLoading = true;
        emit localMediaLoadingChanged();
    }

    m_localMediaService.browseDirectoryWithinRootAsync(root.path, path, [this, requestGeneration, root, openingRoot](LocalMediaService::DirectoryListingResult result) mutable {
        if (requestGeneration != m_localMediaRequestGeneration) {
            return;
        }
        m_localMediaLoading = false;
        emit localMediaLoadingChanged();
        if (!result) {
            if (openingRoot) {
                m_localMediaItems.clear();
                for (int row = 0; row < m_localMediaRoots.count(); ++row) {
                    const auto existing = m_localMediaRoots.rootAt(row);
                    if (existing && existing->id == root.id) {
                        m_localMediaRoots.setRootAvailable(row, false);
                        break;
                    }
                }
                m_currentLocalMediaRoot.reset();
                emit localMediaDirectoryChanged();
            }
            setError(trText(QStringLiteral("local.folderUnavailable")));
            AppLogger::warning(QStringLiteral("local-media"), result.error());
            return;
        }

        m_localMediaCurrentPath = std::move(result->path);
        m_localMediaItems.setItems(std::move(result->items));
        emit localMediaDirectoryChanged();
        AppLogger::info(QStringLiteral("local-media"),
                        QStringLiteral("Loaded %1 local directory entries").arg(m_localMediaItems.count()));
    });
}

void AppViewModel::clearLocalMediaDirectory()
{
    ++m_localMediaRequestGeneration;
    m_currentLocalMediaRoot.reset();
    m_localMediaCurrentPath.clear();
    m_localMediaItems.clear();
    if (m_localMediaLoading) {
        m_localMediaLoading = false;
        emit localMediaLoadingChanged();
    }
    emit localMediaDirectoryChanged();
}

bool AppViewModel::localMediaPathIsInsideRoot(const QString& path) const
{
    if (!m_currentLocalMediaRoot) {
        return false;
    }

    const QFileInfo candidateInfo(path);
    const QFileInfo rootInfo(m_currentLocalMediaRoot->path);
    const auto candidateCanonical = candidateInfo.canonicalFilePath();
    const auto rootCanonical = rootInfo.canonicalFilePath();
    const auto candidate = QDir::fromNativeSeparators(QDir::cleanPath(
        candidateCanonical.isEmpty() ? candidateInfo.absoluteFilePath() : candidateCanonical));
    const auto root = QDir::fromNativeSeparators(QDir::cleanPath(
        rootCanonical.isEmpty() ? rootInfo.absoluteFilePath() : rootCanonical));
    const auto prefix = root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/');
#ifdef Q_OS_WIN
    return candidate.compare(root, Qt::CaseInsensitive) == 0 || candidate.startsWith(prefix, Qt::CaseInsensitive);
#else
    return candidate == root || candidate.startsWith(prefix);
#endif
}

void AppViewModel::refreshScheduledPlaybackTasks()
{
    const auto result = m_repository.loadScheduledPlaybackTasks(m_privacyMode);
    if (!result) {
        AppLogger::warning(QStringLiteral("scheduled-playback"),
                           QStringLiteral("Load scheduled tasks failed: %1").arg(result.error()));
        return;
    }
    m_scheduledPlaybackManager.setTasks(*result, m_privacyMode);
    m_scheduledPlaybackTasks.setTasks(*result);
    emit scheduledPlaybackTasksChanged();
}

void AppViewModel::refreshScheduledEmbySources()
{
    refreshServiceCards();
}

void AppViewModel::setForegroundPlaybackActive(bool active)
{
    m_scheduledPlaybackManager.setForegroundPlaybackActive(active);
}

void AppViewModel::openNavidrome(ServerConfig server, QString password, bool saveCard, bool savedPassword)
{
    if (auto valid = ServiceOperations::validate(server); !valid) {
        setLoading(false);
        setError(valid.error());
        return;
    }
    const auto previousId = saveCard && m_pendingServiceCard ? m_pendingServiceCard->server.id : QString{};
    const auto persist = [this, previousId, server]() {
        if (auto result = ServiceOperations::save(m_repository, server); !result) {
            setError(result.error());
            return false;
        }
        if (!previousId.isEmpty() && previousId != server.id) {
            if (auto removed = ServiceOperations::remove(m_repository, previousId); !removed)
                setError(removed.error());
        }
        if (!server.autoLogin && previousId == server.id && CredentialStore::isAvailable()) {
            if (auto removed = CredentialStore::deletePassword(server.id); !removed) setError(removed.error());
        }
        refreshServiceCards();
        setPendingServiceCard(std::nullopt);
        return true;
    };
    if (password.isEmpty()) {
        setLoading(false);
        if (saveCard) persist();
        else setError(trText("music.auth"));
        return;
    }
    const auto revision = m_serviceEditorRevision;
    const auto generation = ++m_serviceActivationGeneration;
    setLoading(true);
    setPassword({});
    m_navidrome.signIn(server, password, [this, server, password, saveCard, savedPassword, persist, revision, generation](QString error) {
        setLoading(false);
        if (revision != m_serviceEditorRevision || generation != m_serviceActivationGeneration || m_currentView != "services") {
            m_navidrome.reset();
            return;
        }
        if (!error.isEmpty()) {
            if (error == "auth") m_serviceCredentials.forget(server.id);
            setError(trText("music." + error));
            if (savedPassword && error == "auth") emit passwordRequired(server.name, server.username);
            return;
        }
        if (saveCard && !persist()) {
            m_navidrome.reset();
            return;
        }
        if (savedPassword) {
            m_serviceCredentials.remember(server, password);
        } else if (server.autoLogin) {
            if (!CredentialStore::isAvailable()) setError(trText("music.credentials"));
            else if (auto saved = CredentialStore::savePassword(server.id, server.username, password); !saved)
                setError(saved.error());
            else m_serviceCredentials.remember(server, password);
        }
        clearWebDavState();
        clearIptvState();
        m_session.reset();
        setPendingServiceCard(std::nullopt);
        emit currentServerChanged();
        emit currentUserChanged();
        emit loggedInChanged();
        setCurrentView("navidrome");
        AppLogger::info("navidrome", "Connected to music library");
    });
}

void AppViewModel::startLogin(const ServerConfig& server, const QString& password)
{
    if (server.serviceType == ServiceType::Navidrome) {
        openNavidrome(server, password, false);
        return;
    }
    auto* client = clientFor(server.serviceType);
    if (!client) {
        setError(QStringLiteral("Unsupported server type"));
        return;
    }
    if (password.isEmpty()) {
        setError(QStringLiteral("Password is required"));
        return;
    }

    setLoading(true);
    AppLogger::info(QStringLiteral("auth"),
                    QStringLiteral("Login requested for %1 server %2")
                        .arg(serviceTypeToString(server.serviceType), QUrl(server.baseUrl).host()));
    client->login(server, server.username, password, [this](LoginResult result) {
        setLoading(false);
        if (!result) {
            AppLogger::warning(QStringLiteral("auth"), QStringLiteral("Login failed: %1").arg(displayNetworkError(result.error())));
            setError(displayNetworkError(result.error()));
            return;
        }

        m_password.clear();
        emit passwordChanged();
        setSession(std::move(*result));
        AppLogger::info(QStringLiteral("auth"),
                        QStringLiteral("Login succeeded for %1 server %2")
                            .arg(serviceTypeToString(m_session->server.serviceType), QUrl(m_session->server.baseUrl).host()));
        saveSession();
        refreshServiceCards();
        if (m_pendingHistoryReplay && m_pendingHistoryReplay->serviceId == m_session->server.id) {
            const auto historyItem = *m_pendingHistoryReplay;
            m_pendingHistoryReplay.reset();
            replayMediaServerHistory(historyItem);
            return;
        }
        loadServiceHome();
    });
}

void AppViewModel::loadServiceHome()
{
    // A new visit must not inherit counters or callbacks from a previous
    // visit.  In particular, an Emby request can outlive the page that
    // started it; counting its completion against the next visit can leave
    // the transition waiting forever (or complete it too early).
    invalidateHomeLoading();
    resetEmbyRecommendationRuntimeState();

    if (!m_session) {
        m_initialServiceLoadActive = false;
        m_initialServiceHasValidData = false;
        m_initialServiceError.clear();
        setCurrentView(QStringLiteral("services"));
        return;
    }

    clearIptvState();
    m_currentLibrary.reset();
    clearMediaDirectoryState();
    clearServerSearchState();
    m_selectedItem.reset();
    clearSeriesDetails();
    syncSelectedPeople();
    m_items.clear();
    emit currentServerChanged();
    emit currentLibraryChanged();
    emit selectedItemChanged();
    const auto serverId = m_session->server.id;
    const auto requestGeneration = m_homeRequestGeneration;

    // Switch to the home page before the network fan-out.  The page already
    // has an initial loading state, so keeping the card overlay opaque until
    // libraries, resume items, and recommendations all arrive only hides
    // useful feedback and makes a slow Emby server look frozen.
    // Reserve one loading request before publishing the home view so its
    // empty state cannot flash during the single-frame startup delay.
    beginHomeLoading();
    setLoading(true);
    setCurrentView(QStringLiteral("home"));
    m_initialServiceLoadActive = true;
    m_initialServiceHasValidData = false;
    m_initialServiceError.clear();
    QTimer::singleShot(homeDataStartDelayMs, this, [this, serverId, requestGeneration]() {
        if (!m_session || m_session->server.id != serverId
            || !m_initialServiceLoadActive
            || requestGeneration != m_homeRequestGeneration) {
            return;
        }
        refreshHome();
        endHomeLoading();
    });
}

void AppViewModel::loadIptvService(const ServiceCard& card)
{
    const auto playlistResult = m_repository.loadIptvPlaylist(card.server.id);
    if (!playlistResult) {
        setError(playlistResult.error());
        return;
    }
    if (!playlistResult->has_value()) {
        setError(QStringLiteral("IPTV playlist data was not found"));
        return;
    }
    auto channelsResult = m_repository.loadIptvChannels(card.server.id);
    if (!channelsResult) {
        setError(channelsResult.error());
        return;
    }

    applyIptvService(card, std::move(**playlistResult), std::move(*channelsResult));
}

void AppViewModel::applyIptvService(const ServiceCard& card,
                                    IptvPlaylist playlist,
                                    std::vector<IptvChannel> channels)
{
    clearError();
    m_iptvProbe.cancel();
    m_iptvProbeQueue.clear();
    m_iptvProbeActiveUrl.clear();
    m_iptvProbeInFlight = false;
    m_session.reset();
    m_currentIptvCard = card;
    m_currentIptvPlaylist = std::move(playlist);
    if (!m_iptvSearchText.isEmpty()) {
        m_iptvSearchText.clear();
        emit iptvSearchTextChanged();
    }
    m_currentLibrary.reset();
    clearMediaDirectoryState();
    m_selectedItem.reset();
    clearSeriesDetails();
    syncSelectedPeople();
    clearCurrentPlayback();
    m_libraries.clear();
    m_continueItems.clear();
    m_recommendedItems.clear();
    resetEmbyRecommendationRuntimeState();
    m_items.clear();
    emit loggedInChanged();
    emit currentUserChanged();
    emit currentServerChanged();
    emit currentLibraryChanged();
    emit selectedItemChanged();
    emit playbackChanged();

    m_allIptvChannels = IptvParser::mergeChannels(std::move(channels));

    QStringList groups { allIptvGroup() };
    for (const auto& channel : m_allIptvChannels) {
        const auto group = channel.groupName.isEmpty() ? defaultIptvGroup() : channel.groupName;
        if (!groups.contains(group, Qt::CaseInsensitive)) {
            groups.push_back(group);
        }
    }
    std::sort(groups.begin() + 1, groups.end(), [](const QString& left, const QString& right) {
        return left.localeAwareCompare(right) < 0;
    });
    m_iptvGroups = groups;
    emit iptvGroupsChanged();

    if (!m_iptvGroups.contains(m_iptvSelectedGroup, Qt::CaseInsensitive)) {
        m_iptvSelectedGroup = allIptvGroup();
        emit iptvSelectedGroupChanged();
    }
    applyIptvFilters();
    setCurrentView(QStringLiteral("iptv"));
    scheduleIptvProbes(false);
}

void AppViewModel::clearIptvState()
{
    if (!m_currentIptvCard && !m_currentIptvPlaylist && m_allIptvChannels.empty() && m_iptvGroups.isEmpty() && m_currentIptvChannelId.isEmpty()) {
        return;
    }

    const auto hadIptvPlayback = !m_currentIptvChannelId.isEmpty();
    m_iptvProbe.cancel();
    m_iptvProbeQueue.clear();
    m_iptvProbeActiveUrl.clear();
    m_iptvProbeInFlight = false;
    m_currentIptvCard.reset();
    m_currentIptvPlaylist.reset();
    m_currentIptvChannelId.clear();
    m_allIptvChannels.clear();
    m_iptvChannels.clear();
    m_iptvGroups.clear();
    m_iptvSelectedGroup.clear();
    emit currentUserChanged();
    emit currentServerChanged();
    emit iptvGroupsChanged();
    emit iptvSelectedGroupChanged();
    if (hadIptvPlayback) {
        emit playbackChanged();
    }
}

void AppViewModel::applyIptvFilters()
{
    std::vector<IptvChannel> filtered;
    const auto search = m_iptvSearchText.trimmed();
    const auto selectedGroup = m_iptvSelectedGroup.isEmpty() ? allIptvGroup() : m_iptvSelectedGroup;

    for (const auto& channel : m_allIptvChannels) {
        const auto group = channel.groupName.isEmpty() ? defaultIptvGroup() : channel.groupName;
        const auto groupMatches = selectedGroup == allIptvGroup() || group.compare(selectedGroup, Qt::CaseInsensitive) == 0;
        const auto searchMatches = search.isEmpty()
            || channel.name.contains(search, Qt::CaseInsensitive)
            || group.contains(search, Qt::CaseInsensitive);
        if (groupMatches && searchMatches) {
            filtered.push_back(channel);
        }
    }

    m_iptvChannels.setChannels(std::move(filtered));
    scheduleIptvProbes(false);
}

void AppViewModel::loadWebDavService(const ServiceCard& card, const QString& password)
{
    cancelWebDavUploadPreparation();
    resetWebDavFolderCreationState();
    clearError();
    m_session.reset();
    clearIptvState();
    m_currentWebDavCard = card;
    m_webDavPassword = password;
    if (m_m3u8sWebDavCard && m_m3u8sWebDavCard->server.id == card.server.id) {
        m_m3u8sWebDavPassword = password;
    }
    m_webDavHistory.clear();
    m_currentLibrary.reset();
    clearMediaDirectoryState();
    m_selectedItem.reset();
    clearSeriesDetails();
    syncSelectedPeople();
    clearCurrentPlayback();
    m_libraries.clear();
    m_continueItems.clear();
    m_recommendedItems.clear();
    resetEmbyRecommendationRuntimeState();
    m_items.clear();
    emit loggedInChanged();
    emit currentUserChanged();
    emit currentServerChanged();
    emit currentLibraryChanged();
    emit selectedItemChanged();
    emit playbackChanged();
    // The WebDAV directory request is independent of page construction.  Show
    // the page and its loading state immediately instead of keeping the
    // service-card transition blocked until the first PROPFIND completes.
    const auto rootUrl = ensureDirectoryUrl(QUrl(card.server.baseUrl));
    m_webDavDisplayMode = QStringLiteral("default");
    emit webDavDisplayModeChanged();
    m_webDav.setPrivacyMode(m_privacyMode);
    m_webDav.beginServiceSession(card.server, password, rootUrl);
    setCurrentView(QStringLiteral("webdav"));
    loadWebDavDirectory(rootUrl, false);
}

void AppViewModel::clearWebDavState()
{
    m_webDavMediaProbe.cancel();
    m_encryptedHlsPlaybackProxy.cancelPreviews();
    cancelWebDavUploadPreparation();
    resetWebDavFolderCreationState();
    if (!m_currentWebDavCard && m_webDavCurrentUrl.isEmpty() &&
        m_webDavItems.count() == 0 && m_webDavAudioQueue.empty()) {
        return;
    }
    ++m_webDavDirectoryRequestGeneration;
    m_currentWebDavCard.reset();
    m_webDavPassword.clear();
    m_webDavCurrentUrl = QUrl();
    m_webDavHistory.clear();
    clearWebDavAudioPlayback();
    m_webDavDirectoryItems.clear();
    m_webDavAudioQueue.clear();
    m_webDavAudioCurrentIndex = -1;
    emit webDavAudioPlaybackChanged();
    m_webDavItems.clear();
    m_webDav.endServiceSession();
    emit currentServerChanged();
    emit webDavCurrentPathChanged();
}

void AppViewModel::loadWebDavDirectory(const QUrl& url, bool isRefresh)
{
    if (!m_currentWebDavCard) {
        return;
    }
    const auto directoryUrl = ensureDirectoryUrl(url);
    const auto server = m_currentWebDavCard->server;
    const auto password = m_webDavPassword;
    const auto serverId = server.id;
    m_webDavMediaProbe.cancel();
    const auto requestGeneration = ++m_webDavDirectoryRequestGeneration;
    m_webDav.onDirectoryRequestStarted(directoryUrl, isRefresh, isRefresh ? 0 : m_webDav.navigationDirection());
    setLoading(true);
    m_webDavClient.listDirectory(server, password, directoryUrl, [this,
                                                                  directoryUrl,
                                                                  serverId,
                                                                  requestGeneration](WebDavListResult result) {
        if (requestGeneration != m_webDavDirectoryRequestGeneration ||
            !m_currentWebDavCard || m_currentWebDavCard->server.id != serverId) {
            return;
        }
        setLoading(false);
        if (!result) {
            if (credentialsRejected(result.error())) {
                m_serviceCredentials.forget(serverId);
                if (m_m3u8sWebDavServiceId == serverId) m_m3u8sWebDavPassword.clear();
            }
            const auto message = displayNetworkError(result.error());
            m_webDav.onDirectoryLoadFailed(message);
            setError(message);
            return;
        }
        m_encryptedHlsPlaybackProxy.cancelPreviews();
        m_webDavCurrentUrl = directoryUrl;
        m_webDavDirectoryItems = *result;
        m_webDav.onDirectoryLoaded(directoryUrl, std::move(*result));
        // Preserve any active background WebDAV audio queue while navigating folders.
        if (!m_webDavAudioPlaybackActive) {
            rebuildWebDavAudioQueue(m_webDavDirectoryItems);
        }
        emit webDavCurrentPathChanged();
        setCurrentView(QStringLiteral("webdav"));
        if (m_webDavDisplayMode == QStringLiteral("audio") &&
            !m_webDavAudioPlaybackActive && !m_webDavAudioQueue.empty()) {
            startWebDavAudioPlayback();
        }
    });
}

void AppViewModel::requestWebDavPreview(int row)
{
    const auto item = m_webDavItems.itemAt(row);
    if (!item) return;
    requestWebDavPreviewItem(*item);
}

void AppViewModel::requestWebDavPreviewItem(const WebDavItem& item)
{
    if (!m_currentWebDavCard || !item.encryptedHls || item.m3u8sMetadataResolved) return;

    const auto& server = m_currentWebDavCard->server;
    const auto revision = item.etag.isEmpty() && item.lastModified.isEmpty() ? QString {}
        : item.etag + QLatin1Char('|') + item.lastModified;
    m_encryptedHlsPlaybackProxy.resolveIdentifierPreview(
        server, m_webDavPassword, item.url, revision,
        [this, serverId = server.id, directory = m_webDavCurrentUrl, url = item.url](
            EncryptedHlsIdentifierPreviewResult preview) {
            if (!m_currentWebDavCard || m_currentWebDavCard->server.id != serverId ||
                m_webDavCurrentUrl != directory) return;
            if (!preview) {
                AppLogger::warning(QStringLiteral("encrypted-hls"),
                                   QStringLiteral("Unable to resolve WebDAV encrypted media metadata"));
                m_webDav.onM3u8sMetadataResolved(url, {}, {});
                return;
            }
            m_webDav.onM3u8sMetadataResolved(url, preview->identifier, preview->sourceFileName);
        }, item.size);
}

void AppViewModel::recordWebDavPlaybackProgress(double positionSeconds, double durationSeconds, bool completed)
{
    if (!m_currentWebDavCard || !m_selectedItem || m_selectedItem->id.isEmpty()) {
        return;
    }
    const QUrl remoteUrl(m_selectedItem->id, QUrl::StrictMode);
    if (!remoteUrl.isValid()) {
        return;
    }
    const auto duration = static_cast<qint64>(std::max(0.0, durationSeconds));
    if (m_webDavAudioPlaybackActive || m_selectedItem->itemType == QStringLiteral("WebDAV Audio")) {
        if (duration > 0) {
            m_webDav.recordAudioMetadata(m_currentWebDavCard->server.id, remoteUrl, {}, {}, {}, duration);
        }
        return;
    }
    const bool isEncrypted = remoteUrl.path().endsWith(QStringLiteral(".m3u8s"), Qt::CaseInsensitive) ||
        remoteUrl.path().endsWith(QStringLiteral(".m3u8sp"), Qt::CaseInsensitive);
    const bool isPrivate = m_privacyMode || m_currentWebDavCard->server.privateMode;
    m_webDav.recordVideoProgress(m_currentWebDavCard->server.id,
                                 remoteUrl,
                                 m_selectedItem->name,
                                 static_cast<qint64>(std::max(0.0, positionSeconds)),
                                 duration,
                                 completed,
                                 isEncrypted,
                                 isPrivate);
}

void AppViewModel::saveWebDavCredentials(const ServerConfig& server, const QString& password)
{
    if (password.isEmpty() || !server.autoLogin) {
        return;
    }
    if (!CredentialStore::isAvailable()) {
        setError(QStringLiteral("System credential store is unavailable; WebDAV password will be requested when opening this service"));
        return;
    }
    if (auto result = CredentialStore::savePassword(server.id, server.username, password); !result) {
        setError(result.error());
    } else {
        m_serviceCredentials.remember(server, password);
    }
}

std::optional<QString> AppViewModel::loadWebDavPassword(const ServerConfig& server)
{
    const auto cached = m_serviceCredentials.lookup(server);
    if (!cached.value.isEmpty()) return cached.value;
    if (!CredentialStore::isAvailable()) {
        return std::nullopt;
    }
    auto password = CredentialStore::loadPassword(server.id);
    if (!password) {
        setError(password.error());
        return std::nullopt;
    }
    if (*password) m_serviceCredentials.remember(server, **password);
    return *password;
}

QUrl AppViewModel::childWebDavUrl(const QString& name, bool directory) const
{
    auto encoded = QString::fromUtf8(QUrl::toPercentEncoding(name));
    if (directory && !encoded.endsWith(QLatin1Char('/'))) {
        encoded.append(QLatin1Char('/'));
    }
    return ensureDirectoryUrl(m_webDavCurrentUrl).resolved(QUrl(encoded));
}

QString AppViewModel::uniqueLocalPath(const QString& directory, const QString& name) const
{
    const QFileInfo original(QDir(directory).filePath(name));
    if (!original.exists()) {
        return original.absoluteFilePath();
    }

    const auto base = original.completeBaseName();
    const auto suffix = original.suffix();
    for (int index = 1; index < 10000; ++index) {
        const auto candidateName = suffix.isEmpty()
            ? QStringLiteral("%1 (%2)").arg(base).arg(index)
            : QStringLiteral("%1 (%2).%3").arg(base).arg(index).arg(suffix);
        const QFileInfo candidate(QDir(directory).filePath(candidateName));
        if (!candidate.exists()) {
            return candidate.absoluteFilePath();
        }
    }
    return original.absoluteFilePath();
}

void AppViewModel::enqueueWebDavUploadFile(const QString& localPath, const QUrl& remoteUrl)
{
    if (!m_currentWebDavCard) {
        return;
    }
    const QFileInfo info(localPath);
    if (!info.exists() || !info.isFile()) {
        return;
    }
    m_transferManager.enqueueUpload(m_currentWebDavCard->server,
                                    m_webDavPassword,
                                    info.absoluteFilePath(),
                                    remoteUrl,
                                    info.size());
}

void AppViewModel::resetWebDavFolderCreationState()
{
    ++m_webDavFolderCreationGeneration;
    if (m_webDavCreatingFolder) {
        m_webDavCreatingFolder = false;
        emit webDavCreatingFolderChanged();
    }
}

void AppViewModel::cancelWebDavUploadPreparation()
{
    ++m_webDavUploadPreparationGeneration;
    if (m_webDavUploadScanCanceled) {
        m_webDavUploadScanCanceled->store(true, std::memory_order_relaxed);
        m_webDavUploadScanCanceled.reset();
    }
    if (m_webDavUploadPreparing) {
        m_webDavUploadPreparing = false;
        emit webDavUploadPreparingChanged();
    }
}

void AppViewModel::enqueueM3u8sPackageUpload(const EncryptedHlsPackageResult& result)
{
    if (!m_m3u8sWebDavCard) {
        return;
    }
    const QFileInfo packageInfo(result.outputDirectory);
    if (!packageInfo.exists()) {
        return;
    }
    const auto remoteDirectory = ensureDirectoryUrl(QUrl(m_m3u8sWebDavPath));

    // The source planner keeps the selected folder hierarchy below the
    // WebDAV staging root (for example, staging/GBS_250622/lisa/<package>).
    // Only using packageInfo.fileName() here flattened that hierarchy when
    // uploading to WebDAV.  Keep the path relative to the batch staging root
    // so the remote export mirrors the local output tree.
    QString relativePackagePath;
    if (m_m3u8sStagingDirectory) {
        const auto stagingRoot = QFileInfo(m_m3u8sStagingDirectory->path()).absoluteFilePath();
        const auto packagePath = packageInfo.absoluteFilePath();
        const auto relative = QDir(stagingRoot).relativeFilePath(packagePath);
        const auto normalized = QDir::fromNativeSeparators(QDir::cleanPath(relative));
        if (normalized != QStringLiteral(".") &&
            !normalized.isEmpty() &&
            !QDir::isAbsolutePath(normalized) &&
            normalized != QStringLiteral("..") &&
            !normalized.startsWith(QStringLiteral("../"))) {
            relativePackagePath = normalized;
        }
    }
    if (relativePackagePath.isEmpty()) {
        // This should only be reachable for an unexpected package path. Keep
        // the upload safe and fail closed instead of escaping the staging
        // hierarchy through a relative path.
        AppLogger::warning(QStringLiteral("encrypted-hls"),
                           QStringLiteral("Unable to determine the WebDAV-relative package path: %1")
                               .arg(packageInfo.absoluteFilePath()));
        ++m_m3u8sUploadFailures;
        if (!copyM3u8sPath(packageInfo.absoluteFilePath(), m_m3u8sFallbackDirectory)) {
            AppLogger::warning(QStringLiteral("encrypted-hls"),
                               QStringLiteral("Unable to preserve package with invalid WebDAV path locally: %1")
                                   .arg(packageInfo.absoluteFilePath()));
        }
        return;
    }

    const auto encodedRemotePath = [](const QString& relativePath, bool directory) {
        auto encoded = QString::fromUtf8(QUrl::toPercentEncoding(relativePath, "/"));
        if (directory && !encoded.endsWith(QLatin1Char('/'))) {
            encoded.append(QLatin1Char('/'));
        }
        return encoded;
    };
    const auto remotePath = [remoteDirectory, &encodedRemotePath](const QString& relativePath,
                                                                   bool directory) {
        return remoteDirectory.resolved(QUrl(encodedRemotePath(relativePath, directory)));
    };
    const auto addUpload = [this](const QString& localPath, const QUrl& remoteUrl) {
        const auto id = m_transferManager.enqueueUpload(m_m3u8sWebDavCard->server,
                                                        m_m3u8sWebDavPassword,
                                                        localPath,
                                                        remoteUrl,
                                                        QFileInfo(localPath).size());
        m_m3u8sUploadTaskPaths.insert(id, localPath);
        m_m3u8sUploadTaskDone.insert(id, 0);
        m_m3u8sUploadTaskTotals.insert(id, QFileInfo(localPath).size());
        m_m3u8sUploadTotalBytes += QFileInfo(localPath).size();
        ++m_m3u8sPendingUploads;
    };
    const auto addDirectory = [this](const QUrl& url) {
        const auto id = m_transferManager.enqueueCreateDirectory(m_m3u8sWebDavCard->server,
                                                                  m_m3u8sWebDavPassword,
                                                                  url);
        m_m3u8sUploadTaskPaths.insert(id, QString {});
        m_m3u8sUploadTaskDone.insert(id, 0);
        m_m3u8sUploadTaskTotals.insert(id, 0);
        ++m_m3u8sPendingUploads;
    };

    // MKCOL does not create missing ancestors (RFC 4918, section 9.3), so
    // enqueue every directory between the selected remote folder and the
    // package itself in parent-before-child order.
    const auto packageDirectoryRelative = packageInfo.isDir()
        ? relativePackagePath
        : QDir::fromNativeSeparators(QFileInfo(relativePackagePath).path());
    if (packageDirectoryRelative != QStringLiteral(".") &&
        !packageDirectoryRelative.isEmpty()) {
        QString accumulated;
        const auto components = packageDirectoryRelative.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        for (const auto& component : components) {
            if (!accumulated.isEmpty()) {
                accumulated.append(QLatin1Char('/'));
            }
            accumulated.append(component);
            addDirectory(remotePath(accumulated, true));
        }
    }

    if (packageInfo.isFile()) {
        addUpload(packageInfo.absoluteFilePath(), remotePath(relativePackagePath, false));
    } else {
        const auto remoteRoot = remotePath(relativePackagePath, true);
        QDirIterator iterator(packageInfo.absoluteFilePath(), QDir::Files | QDir::Dirs |
            QDir::NoDotAndDotDot | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            iterator.next();
            const auto relative = QDir(packageInfo.absoluteFilePath()).relativeFilePath(iterator.filePath());
            auto remoteRelative = QDir::fromNativeSeparators(QDir::cleanPath(relative));
            if (iterator.fileInfo().isDir()) {
                addDirectory(remoteRoot.resolved(QUrl(encodedRemotePath(remoteRelative, true))));
            } else {
                addUpload(iterator.filePath(), remoteRoot.resolved(QUrl(encodedRemotePath(remoteRelative, false))));
            }
        }
    }
    m_m3u8sUploading = m_m3u8sPendingUploads > 0;
    if (m_m3u8sUploading) {
        m_m3u8sStatus = trText(QStringLiteral("m3u8s.uploadingStatus"));
        emit m3u8sStatusChanged();
    }
    emit m3u8sPackagingChanged();
}

void AppViewModel::finishM3u8sExportIfReady()
{
    if (!m_m3u8sBatchCompleted || m_m3u8sPendingUploads > 0) {
        return;
    }
    m_m3u8sUploading = false;
    cleanupM3u8sStagingDirectory();
    m_m3u8sStatus = m_m3u8sCancelRequested
        ? trText(QStringLiteral("m3u8s.canceledStatus"))
        : (m_m3u8sUploadFailures > 0
            ? trText(QStringLiteral("m3u8s.uploadPartialStatus")).arg(m_m3u8sUploadFailures)
            : trText(QStringLiteral("m3u8s.uploadCompletedStatus")));
    emit m3u8sStatusChanged();
    emit m3u8sPackagingChanged();
}

void AppViewModel::cleanupM3u8sStagingDirectory()
{
    if (!m_m3u8sStagingDirectory) {
        return;
    }
    const auto path = m_m3u8sStagingDirectory->path();
    if (!path.isEmpty() && QDir(path).exists()) {
        QDir staging(path);
        if (!staging.removeRecursively()) {
            AppLogger::warning(QStringLiteral("encrypted-hls"),
                               QStringLiteral("Unable to remove M3U8S staging directory: %1").arg(path));
        }
    }
    m_m3u8sStagingDirectory.reset();
}

void AppViewModel::wireUsageSignals()
{
    connect(&m_scheduledPlaybackManager,
            &ScheduledPlaybackManager::networkTrafficSample,
            this,
            [this](const ServerConfig& server, qint64 bytesReceived) {
                if (bytesReceived <= 0) {
                    return;
                }
                const auto shouldFlush = accumulateUsage(server,
                                                         server.privateMode,
                                                         0,
                                                         bytesReceived,
                                                         0,
                                                         NetworkTrafficCategory::KeepAlive);
                const auto onHistoryPage = m_currentView == QStringLiteral("history");
                if (shouldFlush || onHistoryPage) {
                    flushPendingUsageStats(onHistoryPage);
                }
            });
    connect(&m_embyNetworkClient, &NetworkClient::networkTrafficSample, this, [this](qint64 bytesReceived, qint64 bytesSent) {
        recordNetworkUsageForCurrentService(ServiceType::Emby, bytesReceived, bytesSent);
    });
    connect(&m_jellyfinNetworkClient, &NetworkClient::networkTrafficSample, this, [this](qint64 bytesReceived, qint64 bytesSent) {
        recordNetworkUsageForCurrentService(ServiceType::Jellyfin, bytesReceived, bytesSent);
    });

    auto wireWebDavTraffic = [this](const QString& serviceId,
                                    const QString& serviceName,
                                    const QString& serviceType,
                                    qint64 bytesReceived,
                                    qint64 bytesSent) {
        ServerConfig server;
        server.id = serviceId;
        server.name = serviceName;
        server.serviceType = serviceTypeFromString(serviceType);
        if (server.serviceType == ServiceType::Navidrome) {
            if (m_navidrome.active() && m_navidrome.server().id == serviceId)
                recordNetworkUsage(m_navidrome.server(), bytesReceived, bytesSent);
            return;
        }
        if (m_currentWebDavCard && m_currentWebDavCard->server.id == serviceId) {
            server.privateMode = m_currentWebDavCard->server.privateMode;
        }
        recordNetworkUsage(server, bytesReceived, bytesSent);
    };
    connect(&m_webDavClient, &WebDavClient::networkTrafficSample, this, wireWebDavTraffic);
    connect(&m_transferManager, &TransferManager::networkTrafficSample, this, wireWebDavTraffic);
    connect(&m_webDavPlaybackProxy, &WebDavPlaybackProxy::networkTrafficSample, this,
            [wireWebDavTraffic](const QString& serviceId, const QString& serviceName, const QString& serviceType,
                                qint64 bytesReceived, qint64 bytesSent) {
        if (serviceTypeFromString(serviceType) == ServiceType::WebDAV || serviceTypeFromString(serviceType) == ServiceType::Navidrome) {
            wireWebDavTraffic(serviceId, serviceName, serviceType, bytesReceived, bytesSent);
        }
    });
    connect(&m_encryptedHlsPlaybackProxy,
            &EncryptedHlsPlaybackProxy::networkTrafficSample,
            this,
            wireWebDavTraffic);
    connect(&m_encryptedHlsPlaybackProxy, &EncryptedHlsPlaybackProxy::remoteSpeedChanged,
            this, &AppViewModel::encryptedRemoteSpeedChanged);
    connect(this, &AppViewModel::playbackChanged, this, &AppViewModel::encryptedRemoteSpeedChanged);
}

bool AppViewModel::accumulateUsage(const ServerConfig& server,
                                   bool privacyMode,
                                   qint64 watchSeconds,
                                   qint64 bytesReceived,
                                   qint64 bytesSent,
                                   NetworkTrafficCategory trafficCategory, QDateTime bucket)
{
    if (server.id.isEmpty() || (watchSeconds <= 0 && bytesReceived <= 0 && bytesSent <= 0)) {
        return false;
    }

    const auto key = server.id + (privacyMode ? QStringLiteral(":private:") : QStringLiteral(":normal:"))
        + bucket.toString(QStringLiteral("yyyyMMddHH"));
    auto& pending = m_pendingUsageStats[key];
    pending.server = server;
    pending.bucket = bucket;
    pending.privacyMode = privacyMode;
    pending.watchSeconds += std::max<qint64>(0, watchSeconds);
    if (trafficCategory == NetworkTrafficCategory::KeepAlive) {
        pending.keepAliveNetworkBytesIn += std::max<qint64>(0, bytesReceived);
        pending.keepAliveNetworkBytesOut += std::max<qint64>(0, bytesSent);
    } else {
        pending.networkBytesIn += std::max<qint64>(0, bytesReceived);
        pending.networkBytesOut += std::max<qint64>(0, bytesSent);
    }

    return pending.watchSeconds >= usageWatchFlushSeconds ||
           pending.networkBytesIn + pending.networkBytesOut +
               pending.keepAliveNetworkBytesIn + pending.keepAliveNetworkBytesOut >= usageNetworkFlushBytes;
}

void AppViewModel::flushPendingUsageStats(bool refreshAfterFlush)
{
    if (m_pendingUsageStats.isEmpty()) {
        if (refreshAfterFlush) {
            refreshUsageStats();
        }
        return;
    }

    auto pendingStats = std::exchange(m_pendingUsageStats, {});
    bool wrote = false;
    for (auto it = pendingStats.cbegin(); it != pendingStats.cend(); ++it) {
        const auto& stat = it.value();
        if (auto result = m_repository.addDailyUsage(stat.server,
                                                     stat.privacyMode,
                                                     stat.watchSeconds,
                                                     stat.networkBytesIn,
                                                     stat.networkBytesOut,
                                                     stat.keepAliveNetworkBytesIn,
                                                     stat.keepAliveNetworkBytesOut, stat.bucket);
            !result) {
            AppLogger::warning(QStringLiteral("history"), QStringLiteral("Flush usage stats failed: %1").arg(result.error()));
            auto& retry = m_pendingUsageStats[it.key()];
            retry.server = stat.server;
            retry.bucket = stat.bucket;
            retry.privacyMode = stat.privacyMode;
            retry.watchSeconds += stat.watchSeconds;
            retry.networkBytesIn += stat.networkBytesIn;
            retry.networkBytesOut += stat.networkBytesOut;
            retry.keepAliveNetworkBytesIn += stat.keepAliveNetworkBytesIn;
            retry.keepAliveNetworkBytesOut += stat.keepAliveNetworkBytesOut;
            continue;
        }
        wrote = true;
    }

    if (refreshAfterFlush && wrote) {
        refreshUsageStats();
    }
}

void AppViewModel::refreshUsageStats()
{
    using Result = std::expected<HistoryInsights::Snapshot, QString>;
    const auto generation = ++m_usageGeneration;
    if (m_usagePrivacy != m_privacyMode || m_usageRetention != m_historyRetentionDays) {
        m_usagePrivacy = m_privacyMode;
        m_usageRetention = m_historyRetentionDays;
        applyUsageStats({});
    }
    if (m_usageLoading) return;
    m_usageLoading = true;
    auto* watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation] {
        auto result = watcher->future().takeResult();
        watcher->deleteLater();
        m_usageLoading = false;
        if (generation != m_usageGeneration) {
            refreshUsageStats();
            return;
        }
        if (!result) {
            AppLogger::warning(QStringLiteral("history"), QStringLiteral("Load usage stats failed: %1").arg(result.error()));
            return;
        }
        applyUsageStats(std::move(*result));
    });
    watcher->setFuture(QtConcurrent::run([path = m_databasePathOverride, privacy = m_privacyMode]() -> Result {
        SessionRepository repository(serviceActivationConnectionName(), path);
        auto rows = repository.loadDailyUsageStats(privacy);
        if (!rows) return std::unexpected(rows.error());
        const auto hours = repository.loadHourlyWatchStats(privacy);
        if (!hours) return std::unexpected(hours.error());
        return HistoryInsights::summarize(std::move(*rows), *hours, QDate::currentDate(), repository.historyRetentionDays());
    }));
}

void AppViewModel::applyUsageStats(HistoryInsights::Snapshot snapshot)
{
    m_historyTotalWatchSeconds = snapshot.watch;
    m_historyWatchSummary = std::move(snapshot.summary);
    m_historyNormalNetworkBytesIn = snapshot.normalIn;
    m_historyNormalNetworkBytesOut = snapshot.normalOut;
    m_historyNormalNetworkBytes = snapshot.normalIn + snapshot.normalOut;
    m_historyKeepAliveNetworkBytesIn = snapshot.keepAliveIn;
    m_historyKeepAliveNetworkBytesOut = snapshot.keepAliveOut;
    m_historyKeepAliveNetworkBytes = snapshot.keepAliveIn + snapshot.keepAliveOut;
    m_historyTotalNetworkBytesIn = snapshot.normalIn + snapshot.keepAliveIn;
    m_historyTotalNetworkBytesOut = snapshot.normalOut + snapshot.keepAliveOut;
    m_historyTotalNetworkBytes = m_historyNormalNetworkBytes + m_historyKeepAliveNetworkBytes;
    m_usageStats.setStats(std::move(snapshot.rows));
    emit historyStatsChanged();
}

void AppViewModel::recordNetworkUsage(const ServerConfig& server, qint64 bytesReceived, qint64 bytesSent)
{
    const auto shouldFlush = accumulateUsage(server, m_privacyMode || server.privateMode, 0, bytesReceived, bytesSent);
    const auto onHistoryPage = m_currentView == QStringLiteral("history");
    if (shouldFlush || onHistoryPage) {
        flushPendingUsageStats(onHistoryPage);
    }
}

void AppViewModel::recordNetworkUsageForCurrentService(ServiceType type, qint64 bytesReceived, qint64 bytesSent)
{
    const auto server = currentServerForUsage(type);
    if (!server) {
        return;
    }
    recordNetworkUsage(*server, bytesReceived, bytesSent);
}

void AppViewModel::recordPlaybackNetworkBytes(qint64 bytesReceived)
{
    if (bytesReceived <= 0) {
        return;
    }

    const auto server = currentPlaybackServerForUsage();
    if (!server) {
        return;
    }
    if (server->serviceType == ServiceType::WebDAV) {
        return;
    }

    recordNetworkUsage(*server, bytesReceived, 0);
}

std::optional<ServerConfig> AppViewModel::currentServerForUsage(ServiceType type) const
{
    if (m_session && m_session->server.serviceType == type) {
        return m_session->server;
    }
    if (m_currentIptvCard && m_currentIptvCard->server.serviceType == type) {
        return m_currentIptvCard->server;
    }
    if (m_currentWebDavCard && m_currentWebDavCard->server.serviceType == type) {
        return m_currentWebDavCard->server;
    }
    if (m_pendingServiceCard && m_pendingServiceCard->server.serviceType == type) {
        return m_pendingServiceCard->server;
    }
    return std::nullopt;
}

std::optional<ServerConfig> AppViewModel::currentPlaybackServerForUsage() const
{
    if (m_playbackOrigin == PlaybackOrigin::Navidrome && m_navidrome.active()) return m_navidrome.server();
    if (m_playbackOrigin == PlaybackOrigin::MediaServer && m_session) {
        return m_session->server;
    }
    if (m_playbackOrigin == PlaybackOrigin::Iptv && m_currentIptvCard) {
        return m_currentIptvCard->server;
    }
    if (m_playbackOrigin == PlaybackOrigin::WebDav && m_currentWebDavCard) {
        return m_currentWebDavCard->server;
    }
    if (m_playbackOrigin == PlaybackOrigin::Local) {
        return ServerConfig {.id = QStringLiteral("builtin-local-playback"), .name = trText(QStringLiteral("local.title")),
                             .serviceType = ServiceType::Local};
    }
    if (m_playbackOrigin == PlaybackOrigin::Link) {
        return linkPlaybackUsageServer();
    }
    return std::nullopt;
}

void AppViewModel::beginPlaybackUsageTracking()
{
    if (m_playbackUsageActive) {
        return;
    }
    const auto server = currentPlaybackServerForUsage();
    if (!server) {
        return;
    }

    m_playbackUsageServer = *server;
    m_playbackUsageLastWallClock = QDateTime::currentDateTimeUtc();
    m_playbackUsagePaused = false;
    m_playbackUsageActive = true;
}

void AppViewModel::recordPlaybackUsageUntilNow()
{
    if (!m_playbackUsageActive || !m_playbackUsageServer || !m_playbackUsageLastWallClock.isValid()) {
        return;
    }

    const auto now = QDateTime::currentDateTimeUtc();
    const auto elapsedMs = m_playbackUsageLastWallClock.msecsTo(now);
    if (elapsedMs <= 0) {
        return;
    }
    if (m_playbackUsagePaused) {
        m_playbackUsageLastWallClock = now;
        return;
    }

    const auto elapsedSeconds = elapsedMs / 1000;
    if (elapsedSeconds <= 0) {
        return;
    }
    bool shouldFlush = false;
    forEachUsageHour(m_playbackUsageLastWallClock, elapsedSeconds, [&](QDateTime bucket, qint64 seconds) {
        shouldFlush |= accumulateUsage(*m_playbackUsageServer, m_privacyMode || m_playbackUsageServer->privateMode,
                                       seconds, 0, 0, NetworkTrafficCategory::Normal, bucket);
    });
    m_playbackUsageLastWallClock = m_playbackUsageLastWallClock.addSecs(elapsedSeconds);
    const auto onHistoryPage = m_currentView == QStringLiteral("history");
    if (shouldFlush || onHistoryPage) {
        flushPendingUsageStats(onHistoryPage);
    }
}

void AppViewModel::finishPlaybackUsageTracking()
{
    if (!m_playbackUsageActive) {
        return;
    }
    recordPlaybackUsageUntilNow();
    m_playbackUsageActive = false;
    m_playbackUsagePaused = false;
    m_playbackUsageServer.reset();
    m_playbackUsageLastWallClock = {};
    flushPendingUsageStats(m_currentView == QStringLiteral("history"));
}

void AppViewModel::applyReportedPlaybackProgress(const QString& itemId, qint64 positionTicks)
{
    if (itemId.isEmpty()) {
        return;
    }

    const auto normalizedTicks = std::max<qint64>(0, positionTicks);
    double playedPercentage = 0.0;
    bool played = false;
    bool selectedChanged = false;

    if (m_selectedItem && m_selectedItem->id == itemId) {
        playedPercentage = playbackPercentageForTicks(*m_selectedItem, normalizedTicks);
        played = m_selectedItem->played || playedPercentage >= 99.5;
        if (m_selectedItem->playbackPositionTicks != normalizedTicks) {
            m_selectedItem->playbackPositionTicks = normalizedTicks;
            selectedChanged = true;
        }
        if (std::abs(m_selectedItem->playedPercentage - playedPercentage) > 0.01) {
            m_selectedItem->playedPercentage = playedPercentage;
            selectedChanged = true;
        }
        if (m_selectedItem->played != played) {
            m_selectedItem->played = played;
            selectedChanged = true;
        }
    }

    m_recentPlaybackProgress.insert(itemId,
                                    PlaybackProgressSnapshot {
                                        .positionTicks = normalizedTicks,
                                        .playedPercentage = playedPercentage,
                                        .played = played,
                                        .reportedAt = QDateTime::currentDateTimeUtc(),
                                    });

    m_continueItems.updatePlaybackProgress(itemId, normalizedTicks, playedPercentage, played);
    m_items.updatePlaybackProgress(itemId, normalizedTicks, playedPercentage, played);
    m_serverSearchResults.updatePlaybackProgress(itemId, normalizedTicks, playedPercentage, played);
    m_seriesEpisodes.updatePlaybackProgress(itemId, normalizedTicks, playedPercentage, played);

    if (selectedChanged) {
        emit selectedItemChanged();
    }
}

void AppViewModel::mergeRecentPlaybackProgress(std::vector<MediaItem>& items) const
{
    if (m_recentPlaybackProgress.isEmpty() || items.empty()) {
        return;
    }

    const auto now = QDateTime::currentDateTimeUtc();
    for (auto& item : items) {
        const auto snapshot = m_recentPlaybackProgress.constFind(item.id);
        if (snapshot == m_recentPlaybackProgress.cend() || !snapshot->reportedAt.isValid()) {
            continue;
        }
        const auto ageMs = snapshot->reportedAt.msecsTo(now);
        if (ageMs < 0 || ageMs > recentPlaybackProgressMergeMs) {
            continue;
        }
        item.playbackPositionTicks = snapshot->positionTicks;
        item.playedPercentage = snapshot->playedPercentage;
        item.played = snapshot->played;
    }
}

void AppViewModel::setCurrentView(QString view)
{
    if (m_currentView == view) {
        return;
    }
    // A successful PlaybackInfo callback relinquishes its pending flag before
    // entering the player. Every other navigation invalidates pending work.
    invalidateMediaServerPlaybackRequest();
    // A service-card activation is allowed to spend the opening transition
    // preparing data, but a toolbar navigation can leave the services page
    // before that work commits.  Invalidate the generation before publishing
    // the new view so a late watcher/queued commit cannot resurrect the card
    // or leave the global loading state stuck.
    if (m_currentView == QStringLiteral("services") && view != QStringLiteral("services")
        && (m_serviceActivationInFlight || m_serviceCardTransitionActive
            || m_pendingServiceActivationCommit || m_initialServiceLoadActive)) {
        invalidateServiceActivation();
    }
    if (view != QStringLiteral("home")
        && (m_currentView == QStringLiteral("home")
            || m_homeLoadingRequests > 0)) {
        // Home requests are tied to the page visit, not merely to a server
        // id.  Invalidate unfinished requests before navigating away so late
        // Emby callbacks cannot consume the next visit's loading counter or
        // update its models while another page is visible.
        invalidateHomeLoading();
        setLoading(false);
    }
    if (view != QStringLiteral("home")) {
        m_initialServiceLoadActive = false;
    }
    // The built-in service pages now load their local indexes asynchronously.
    // Bump each page generation when it is left so a late worker result cannot
    // rebuild a model during another page's transition.  Keep the models alive
    // while entering the player; returning from playback should remain instant.
    if (m_currentView == QStringLiteral("local") && view != QStringLiteral("local")
        && view != QStringLiteral("player")) {
        ++m_localMediaRootsRequestGeneration;
    }
    if (m_currentView == QStringLiteral("link") && view != QStringLiteral("link")
        && view != QStringLiteral("player")) {
        ++m_linkPlaybackHistoryRequestGeneration;
    }
    if (m_currentView == QStringLiteral("m3u8sManager")
        && view != QStringLiteral("m3u8sManager")) {
        ++m_tsslRefreshGeneration;
    }
    if (m_currentView == QStringLiteral("globalHistory") && view != m_currentView) {
        cancelHistoryBatch();
        m_globalPlaybackHistory.selectLoaded(false);
    }
    if (m_currentView == QStringLiteral("globalHistory") &&
        view != QStringLiteral("globalHistory") && view != QStringLiteral("player")) {
        ++m_globalHistoryRequestGeneration;
        if (m_globalHistoryLoading) {
            // A canceled source switch must not reappear under the new filter.
            m_globalHistorySummary.clear();
            m_globalPlaybackHistory.clear();
            m_globalHistoryHasMore = false;
            m_globalHistoryLoading = false;
            emit globalHistoryStateChanged();
        }
        ++m_globalHistoryReplayGeneration;
        m_pendingHistoryReplay.reset();
        setLoading(false);
    }
    m_currentView = std::move(view);
    emit currentViewChanged();
    if (m_currentView == QStringLiteral("home")) {
        // Cache-first home: when a recent refresh already populated the
        // models for this session, keep showing them and revalidate quietly
        // after the enter transition instead of replaying the loading panel.
        enterHomeWithCachedData();
    }
}

void AppViewModel::setLoading(bool value)
{
    if (m_loading == value) {
        return;
    }
    m_loading = value;
    emit loadingChanged();
}

void AppViewModel::setPendingServiceCard(std::optional<ServiceCard> card)
{
    m_pendingServiceCard = std::move(card);
    notifyLoadingServiceCardIdChanged();
}

void AppViewModel::notifyLoadingServiceCardIdChanged()
{
    const auto id = loadingServiceCardId();
    if (id == m_publishedLoadingServiceCardId) return;
    m_publishedLoadingServiceCardId = id;
    emit loadingServiceCardIdChanged();
}

void AppViewModel::setEpisodeSwitching(bool value)
{
    if (m_episodeSwitching == value) {
        return;
    }
    m_episodeSwitching = value;
    emit episodeSwitchingChanged();
}

void AppViewModel::beginHomeLoading()
{
    const auto wasLoading = homeLoading();
    ++m_homeLoadingRequests;
    if (!wasLoading) {
        emit homeLoadingChanged();
    }
}

bool AppViewModel::reuseCachedHomeData() const
{
    if (!m_session || m_currentView != QStringLiteral("home")
        || m_lastHomeRefreshAt.isNull() || homeLoading()) {
        // homeLoading() also covers the activation path: loadServiceHome
        // reserves a loading request before publishing the view, and that
        // visit already refreshes everything itself.
        return false;
    }
    if (m_lastHomeRefreshAt.msecsTo(QDateTime::currentDateTimeUtc()) >= homeCacheFreshMs) {
        return false;
    }
    return m_libraries.rowCount() > 0 || m_continueItems.count() > 0
        || m_recommendedItems.count() > 0;
}

void AppViewModel::backgroundRefreshHome()
{
    if (!m_session || m_currentView != QStringLiteral("home")) return;
    // Do not invalidate a recommendation callback which still owns its refresh flag.
    if (homeLoading() || m_embyRecommendationRefreshing || m_homeCacheRefreshing) {
        m_homeCacheWarmTimer.start(homeCacheWarmDelayMs);
        return;
    }

    // Quiet pass: callbacks swap models in place; the loading counter and
    // spinner stay untouched. Bumping the shared generation cancels any
    // in-flight visible visit's requests, and leaving home (which invalidates
    // that counter again) also silences this pass.
    ++m_homeRequestGeneration;
    m_homeCacheRefreshing = true;
    refreshHome();
}

void AppViewModel::enterHomeWithCachedData()
{
    if (!reuseCachedHomeData()) {
        return;
    }

    m_initialServiceLoadActive = false;
    m_initialServiceHasValidData = false;
    m_initialServiceError.clear();
    setLoading(false);
    AppLogger::info(QStringLiteral("home"),
                    QStringLiteral("Serving cached home data for %1; revalidating in background")
                        .arg(QUrl(m_session->server.baseUrl).host()));
    if (!m_homeCacheRefreshing) {
        m_homeCacheWarmTimer.start(homeCacheWarmDelayMs);
    }
}

void AppViewModel::endHomeLoading()
{
    if (m_homeLoadingRequests <= 0) {
        return;
    }

    const auto wasLoading = homeLoading();
    --m_homeLoadingRequests;
    if (wasLoading && !homeLoading()) {
        emit homeLoadingChanged();
    }
    if (m_initialServiceLoadActive
        && (m_initialServiceHasValidData || !homeLoading())) {
        completeInitialServiceLoad();
    }
}

void AppViewModel::invalidateHomeLoading()
{
    ++m_homeRequestGeneration;
    // Leaving home also silences the quiet cache-refresh pass: a response
    // arriving while another page is visible must never swap the home rails
    // (the same rule the visible-request guard enforces), and openLibrary()
    // relies on this to stop a pending warm refresh before switching servers.
    m_homeCacheWarmTimer.stop();
    if (m_homeCacheRefreshing) {
        m_homeCacheRefreshing = false;
        emit homeLoadingChanged();
    }
    const auto recommendationStateChanged = m_embyRecommendationRefreshing
        || m_embyRecommendationGenresLoading;
    m_embyRecommendationRefreshing = false;
    m_embyRecommendationGenresLoading = false;
    ++m_embyRecommendationGenreRequestId;
    if (m_embyRecommendationStatus == QStringLiteral("refreshing")) {
        m_embyRecommendationStatus = m_embyRecommendationUpdatedAt.isValid()
            ? QStringLiteral("updated")
            : QStringLiteral("idle");
    }
    if (recommendationStateChanged) {
        emit embyRecommendationSettingsChanged();
    }
    if (m_homeLoadingRequests <= 0) {
        return;
    }

    m_homeLoadingRequests = 0;
    emit homeLoadingChanged();
}

void AppViewModel::setLibraryItemsLoading(bool value)
{
    if (m_libraryItemsLoading == value) {
        return;
    }

    m_libraryItemsLoading = value;
    emit libraryItemsLoadingChanged();
}

bool AppViewModel::failInitialServiceLoad(const QString& message)
{
    if (!m_initialServiceLoadActive || !m_session) {
        return false;
    }

    m_serviceCredentials.forget(m_session->server.id);
    m_initialServiceLoadActive = false;
    m_initialServiceHasValidData = false;
    invalidateHomeLoading();
    backToServices();
    setError(message);
    return true;
}

void AppViewModel::completeInitialServiceLoad()
{
    if (!m_initialServiceLoadActive) {
        return;
    }

    // Once any useful home collection has arrived, remaining requests are
    // background work.  Only wait for the counter to drain when every initial
    // collection was empty/invalid so the existing error path is preserved.
    if (!m_initialServiceHasValidData && homeLoading()) {
        return;
    }

    if (!m_initialServiceHasValidData) {
        const auto message = m_initialServiceError.isEmpty()
            ? QStringLiteral("Server returned no valid media data")
            : m_initialServiceError;
        failInitialServiceLoad(message);
        return;
    }

    const auto partialError = m_initialServiceError;
    m_initialServiceLoadActive = false;
    m_initialServiceError.clear();
    // Service-card activation is released only after the QML expansion
    // barrier.  Once one valid collection is available, navigate immediately
    // while the remaining requests continue in the background; adding another
    // fixed delay here leaves the full-page overlay frozen and makes
    // fast/cached services feel unresponsive.
    if (!m_session || (m_currentView != QStringLiteral("services")
                      && m_currentView != QStringLiteral("home"))) {
        return;
    }
    // Hide the initial loading panel immediately.  Late recommendation or
    // library callbacks keep their generation and can still update models,
    // but no longer hold the first frame of the home page hostage.
    if (m_homeLoadingRequests > 0) {
        m_homeLoadingRequests = 0;
        emit homeLoadingChanged();
    }
    setLoading(false);
    if (m_currentView == QStringLiteral("services")) {
        setCurrentView(QStringLiteral("home"));
    }
    if (!partialError.isEmpty()) {
        setError(partialError);
    }
}

void AppViewModel::setError(QString message)
{
    const auto presentation = ErrorPresentation::fromMessage(message);
    if (m_errorMessage == message && m_errorPresentation.details == presentation.details
        && m_errorPresentation.summaryKey == presentation.summaryKey) {
        return;
    }
    m_errorMessage = std::move(message);
    m_errorPresentation = presentation;
    emit errorMessageChanged();
}

void AppViewModel::setWebDavTsslStatus(QString message)
{
    if (m_webDavTsslStatus == message) {
        return;
    }
    m_webDavTsslStatus = std::move(message);
    emit webDavTsslStatusChanged();
}

void AppViewModel::setSession(UserSession session)
{
    invalidateMediaServerPlaybackRequest();
    m_session = std::move(session);
    emit loggedInChanged();
    emit currentUserChanged();
}

void AppViewModel::saveSession()
{
    if (!m_session) {
        return;
    }
    m_serviceCredentials.forget(m_session->server.id);
    if (auto saveResult = m_repository.saveSession(*m_session); !saveResult) {
        setError(saveResult.error());
    }
}

bool AppViewModel::verifyPrivacyPin(const QString& pin) const
{
    return ServiceOperations::verifyPrivacyPin(m_repository, pin);
}

QString AppViewModel::privacyPinHash(const QString& pin, const QString& salt) const
{
    return QString::fromLatin1(QCryptographicHash::hash((salt + QLatin1Char(':') + pin).toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool AppViewModel::pinLooksValid(const QString& pin) const
{
    return validPinText(pin);
}
