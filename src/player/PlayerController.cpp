#include "player/PlayerController.h"

#include "player/D3D11AdapterPreference.h"
#include "network/TlsCertificateStore.h"
#include "utils/AppLogger.h"

#include <mpv/client.h>
#include <mpv/render_gl.h>

#include <algorithm>
#include <array>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QRegularExpression>
#include <QScreen>
#include <QSurfaceFormat>
#include <QVariant>
#include <QWindow>
#include <QStringList>
#include <cmath>
#include <clocale>
#include <initializer_list>
#include <utility>
#include <optional>
#include <vector>

#ifdef Q_OS_MACOS
#include <QEventLoop>
#include <QThread>
#include <chrono>
#include <future>
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <thread>
#endif

namespace {
constexpr uint64_t propertyTimePos = 1;
constexpr uint64_t propertyDuration = 2;
constexpr uint64_t propertyPause = 3;
constexpr uint64_t propertyVolume = 4;
constexpr uint64_t propertySpeed = 5;
constexpr uint64_t propertyTrackList = 6;
constexpr uint64_t propertyPausedForCache = 7;
constexpr uint64_t propertyCacheBufferingState = 8;
constexpr uint64_t propertySeeking = 9;
constexpr uint64_t propertyIdleActive = 10;
constexpr uint64_t propertyDemuxerCacheDuration = 11;
constexpr uint64_t propertyMetadata = 12;
constexpr uint64_t propertyDemuxerCacheTime = 13;
constexpr uint64_t externalSubtitleCommandReply = 1001;
constexpr uint64_t liveOptionReply = 1002;
constexpr auto staleBufferingRateMs = 3000;

QString safeMpvLogText(const QString& text)
{
    static const QRegularExpression sensitivePattern(
        QStringLiteral(R"((https?://|\b(api[_-]?key|access[_-]?token|authorization|cookie|password)\b))"),
        QRegularExpression::CaseInsensitiveOption);
    return sensitivePattern.match(text).hasMatch()
        ? QStringLiteral("Network diagnostic redacted")
        : text;
}

QString currentGpuContext(mpv_handle* handle)
{
    auto* context = mpv_get_property_string(handle, "current-gpu-context");
    const auto name = context ? QString::fromUtf8(context) : QString();
    mpv_free(context);
    return name;
}

void configureSmoothVideoPlayback(mpv_handle* handle,
                                  bool liveStream,
                                  bool hardwareDecoding,
                                  bool smoothInterpolation,
                                  double subtitleScale)
{
    const auto simpleTiming = liveStream || !smoothInterpolation;
    const auto subScaleStr = QByteArray::number(std::clamp(subtitleScale, 0.6, 2.0), 'f', 2);
    const std::initializer_list<std::pair<const char*, const char*>> options {
        { "hwdec", hardwareDecoding ? "auto" : "no" },
        { "video-sync", simpleTiming ? "audio" : "display-resample" },
        { "interpolation", simpleTiming ? "no" : "yes" },
        { "tscale", "oversample" },
        { "sub-scale", subScaleStr.constData() },
    };

    auto allConfigured = true;
    for (const auto& [name, value] : options) {
        const auto result = mpv_set_option_string(handle, name, value);
        if (result >= 0) {
            continue;
        }
        allConfigured = false;
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to configure libmpv option %1: %2")
                               .arg(QString::fromLatin1(name),
                                    QString::fromUtf8(mpv_error_string(result))));
    }

    if (allConfigured) {
        AppLogger::info(QStringLiteral("player"), simpleTiming
            ? QStringLiteral("Configured playback without frame interpolation")
            : QStringLiteral("Configured smooth video playback profile"));
    }
}

QString normalizedVideoAspectMode(const QString& mode)
{
    const auto key = mode.trimmed().toLower();
    if (key == QStringLiteral("fill") || key == QStringLiteral("16:9") || key == QStringLiteral("4:3")) {
        return key;
    }
    return QStringLiteral("fit");
}

#ifdef Q_OS_WIN
std::uint64_t packedLuid(const LUID& luid)
{
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(luid.HighPart)) << 32) | luid.LowPart;
}

std::optional<GraphicsAdapterInfo> describeAdapter(IDXGIAdapter1* adapter)
{
    DXGI_ADAPTER_DESC1 desc {};
    if (!adapter || FAILED(adapter->GetDesc1(&desc))) return std::nullopt;
    return GraphicsAdapterInfo {
        QString::fromWCharArray(desc.Description).trimmed(),
        packedLuid(desc.AdapterLuid),
        (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0,
    };
}

// Reads the per-application choice from Windows Settings > Display > Graphics.
WindowsGpuPreference userGpuPreferenceForThisExecutable()
{
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) return WindowsGpuPreference::Unspecified;
    path.resize(length);

    constexpr auto subKey = L"Software\\Microsoft\\DirectX\\UserGpuPreferences";
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, subKey, path.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS
        || bytes < sizeof(wchar_t)) {
        return WindowsGpuPreference::Unspecified;
    }
    std::wstring value(bytes / sizeof(wchar_t), L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, subKey, path.c_str(), RRF_RT_REG_SZ, nullptr, value.data(), &bytes)
        != ERROR_SUCCESS) {
        return WindowsGpuPreference::Unspecified;
    }
    value.resize(wcsnlen(value.c_str(), value.size()));
    return parseWindowsGpuPreference(QString::fromStdWString(value));
}

QString adapterSignaturePart(IDXGIAdapter1* adapter)
{
    DXGI_ADAPTER_DESC1 desc {};
    if (!adapter || FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) return {};
    LARGE_INTEGER driverVersion {};
    // Documented way to read the user-mode driver version of a DXGI adapter.
    if (FAILED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driverVersion))) driverVersion.QuadPart = 0;
    return QStringLiteral("%1:%2:%3:%4:%5:%6")
        .arg(desc.VendorId, 4, 16, QLatin1Char('0'))
        .arg(desc.DeviceId, 4, 16, QLatin1Char('0'))
        .arg(desc.SubSysId, 8, 16, QLatin1Char('0'))
        .arg(desc.Revision)
        .arg(static_cast<qulonglong>(driverVersion.QuadPart), 16, 16, QLatin1Char('0'))
        .arg(QString::fromWCharArray(desc.Description).trimmed());
}

// mpv creates its D3D11 device (and therefore its D3D11VA decoder) on DXGI's
// default adapter unless `d3d11-adapter` is set. On hybrid-graphics laptops
// that is the integrated GPU, which cannot sustain 4K60 HEVC decoding plus
// gpu-next rendering. Point mpv at the high-performance adapter instead.
//
// Returns a stable signature of this machine's graphics configuration
// (hardware adapters, driver versions, Windows GPU preference and the chosen
// D3D11 adapter) used to remember the better GPU API per machine.
QString configureD3D11Adapter(mpv_handle* handle)
{
    using Microsoft::WRL::ComPtr;
    using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);

    HMODULE dxgiModule = LoadLibraryW(L"dxgi.dll");
    if (!dxgiModule) return {};
    std::optional<QString> adapterName;
    QStringList listing;
    QStringList signatureParts;
    QString highPerformanceName;
    const auto userPreference = userGpuPreferenceForThisExecutable();
    {
        const auto createFactory = reinterpret_cast<CreateFactory>(
            reinterpret_cast<void*>(GetProcAddress(dxgiModule, "CreateDXGIFactory1")));
        ComPtr<IDXGIFactory1> factory;
        if (createFactory && SUCCEEDED(createFactory(IID_PPV_ARGS(&factory)))) {
            // Same enumeration that mpv uses for its default and name matching.
            std::vector<GraphicsAdapterInfo> enumerationOrder;
            for (UINT index = 0;; ++index) {
                ComPtr<IDXGIAdapter1> adapter;
                if (FAILED(factory->EnumAdapters1(index, &adapter))) break;
                if (auto part = adapterSignaturePart(adapter.Get()); !part.isEmpty()) {
                    signatureParts.push_back(part);
                }
                if (auto info = describeAdapter(adapter.Get())) {
                    listing.push_back(QStringLiteral("[%1] %2").arg(index).arg(info->description));
                    enumerationOrder.push_back(std::move(*info));
                }
            }

            std::optional<GraphicsAdapterInfo> highPerformance;
            ComPtr<IDXGIFactory6> factory6; // Windows 10 1803 and newer.
            if (SUCCEEDED(factory.As(&factory6))) {
                for (UINT index = 0;; ++index) {
                    ComPtr<IDXGIAdapter1> adapter;
                    if (FAILED(factory6->EnumAdapterByGpuPreference(
                            index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)))) {
                        break;
                    }
                    auto info = describeAdapter(adapter.Get());
                    if (info && !info->software && !info->description.isEmpty()) {
                        highPerformance = std::move(info);
                        break;
                    }
                }
            }
            if (highPerformance) highPerformanceName = highPerformance->description;
            adapterName = d3d11AdapterOverride(enumerationOrder, highPerformance, userPreference);
        }
    }
    FreeLibrary(dxgiModule);

    AppLogger::info(QStringLiteral("player"),
                    QStringLiteral("DXGI adapters: %1; high-performance: %2; Windows GPU preference: %3")
                        .arg(listing.isEmpty() ? QStringLiteral("none") : listing.join(QStringLiteral(", ")),
                             highPerformanceName.isEmpty() ? QStringLiteral("unavailable") : highPerformanceName,
                             userPreference == WindowsGpuPreference::PowerSaving ? QStringLiteral("power saving")
                             : userPreference == WindowsGpuPreference::HighPerformance
                                 ? QStringLiteral("high performance")
                                 : QStringLiteral("unspecified")));
    QString signature;
    if (!signatureParts.isEmpty()) {
        signatureParts.push_back(QStringLiteral("preference:%1").arg(static_cast<int>(userPreference)));
        signatureParts.push_back(QStringLiteral("d3d11-adapter:%1").arg(adapterName.value_or(QString())));
        signature = QString::fromLatin1(QCryptographicHash::hash(signatureParts.join(u'\n').toUtf8(),
                                                                 QCryptographicHash::Sha256)
                                            .toHex()
                                            .left(16));
    }
    if (!adapterName) {
        AppLogger::info(QStringLiteral("player"), QStringLiteral("D3D11 video output keeps the default adapter"));
        return signature;
    }

    const auto encoded = adapterName->toUtf8();
    const auto result = mpv_set_option_string(handle, "d3d11-adapter", encoded.constData());
    if (result < 0) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to select D3D11 adapter %1: %2")
                               .arg(*adapterName, QString::fromUtf8(mpv_error_string(result))));
        return signature;
    }
    AppLogger::info(QStringLiteral("player"),
                    QStringLiteral("D3D11 video output and D3D11VA decoding use adapter %1").arg(*adapterName));
    return signature;
}
#endif

QString endFileReasonName(mpv_end_file_reason reason)
{
    switch (reason) {
    case MPV_END_FILE_REASON_EOF:
        return QStringLiteral("eof");
    case MPV_END_FILE_REASON_STOP:
        return QStringLiteral("stop");
    case MPV_END_FILE_REASON_QUIT:
        return QStringLiteral("quit");
    case MPV_END_FILE_REASON_ERROR:
        return QStringLiteral("error");
    case MPV_END_FILE_REASON_REDIRECT:
        return QStringLiteral("redirect");
    }
    return QStringLiteral("unknown");
}

QString displayNameFor(const TrackInfo& track)
{
    QStringList parts;
    if (!track.language.isEmpty()) {
        parts.push_back(track.language);
    }
    if (!track.title.isEmpty()) {
        parts.push_back(track.title);
    }
    if (!track.codec.isEmpty()) {
        parts.push_back(track.codec);
    }
    if (parts.isEmpty()) {
        parts.push_back(QStringLiteral("#%1").arg(track.id));
    }
    return parts.join(QStringLiteral(" · "));
}

struct VideoTrackDetails {
    bool available { false };
    bool selected { false };
    bool albumArt { false };
    QString codec;
    int width { -1 };
    int height { -1 };
    double frameRate { 0.0 };
    qint64 bitrate { 0 };
};

QString trimNumberText(QString value)
{
    while (value.contains(QLatin1Char('.')) && value.endsWith(QLatin1Char('0'))) {
        value.chop(1);
    }
    if (value.endsWith(QLatin1Char('.'))) {
        value.chop(1);
    }
    return value;
}

QString formatVideoResolution(int width, int height)
{
    if (width <= 0 || height <= 0) {
        return {};
    }
    return QStringLiteral("%1 x %2").arg(width).arg(height);
}

QString formatVideoCodec(QString codec)
{
    codec = codec.trimmed();
    if (codec.isEmpty()) {
        return {};
    }
    return codec.toUpper();
}

QString formatFrameRate(double frameRate)
{
    if (!std::isfinite(frameRate) || frameRate <= 0.0) {
        return {};
    }
    return QStringLiteral("%1 fps").arg(trimNumberText(QString::number(frameRate, 'f', 2)));
}

QString formatBitrate(qint64 bitsPerSecond)
{
    if (bitsPerSecond <= 0) {
        return {};
    }
    if (bitsPerSecond >= 1000 * 1000) {
        return QStringLiteral("%1 Mbps").arg(trimNumberText(QString::number(static_cast<double>(bitsPerSecond) / 1000000.0, 'f', 2)));
    }
    if (bitsPerSecond >= 1000) {
        return QStringLiteral("%1 Kbps").arg(trimNumberText(QString::number(static_cast<double>(bitsPerSecond) / 1000.0, 'f', 1)));
    }
    return QStringLiteral("%1 bps").arg(bitsPerSecond);
}
}

TrackListModel::TrackListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int TrackListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_tracks.size());
}

int TrackListModel::count() const
{
    return rowCount();
}

QVariant TrackListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }

    const auto& track = m_tracks[static_cast<size_t>(index.row())];
    switch (role) {
    case IdRole:
        return track.id;
    case TypeRole:
        return track.type;
    case TitleRole:
        return track.title;
    case LanguageRole:
        return track.language;
    case CodecRole:
        return track.codec;
    case SelectedRole:
        return track.selected;
    case DisplayNameRole:
        return displayNameFor(track);
    default:
        return {};
    }
}

QHash<int, QByteArray> TrackListModel::roleNames() const
{
    return {
        { IdRole, "trackId" },
        { TypeRole, "trackType" },
        { TitleRole, "title" },
        { LanguageRole, "language" },
        { CodecRole, "codec" },
        { SelectedRole, "selected" },
        { DisplayNameRole, "displayName" },
    };
}

void TrackListModel::setTracks(std::vector<TrackInfo> tracks)
{
    if (m_tracks == tracks) return;
    beginResetModel();
    m_tracks = std::move(tracks);
    endResetModel();
    emit countChanged();
}

const TrackInfo* TrackListModel::trackAt(int row) const
{
    if (row < 0 || row >= rowCount()) {
        return nullptr;
    }
    return &m_tracks[static_cast<size_t>(row)];
}

PlayerController::PlayerController(QObject* parent)
    : QObject(parent)
{
    m_eventTimer.setInterval(40);
    connect(&m_eventTimer, &QTimer::timeout, this, &PlayerController::processEvents);
    m_playbackMetricsTimer.setInterval(1000);
    connect(&m_playbackMetricsTimer, &QTimer::timeout, this, &PlayerController::samplePlaybackMetrics);
}

PlayerController::~PlayerController()
{
    shutdown();
}

bool PlayerController::initialize(qintptr windowId, bool preferVulkanVideoOutput)
{
    m_headlessAudioOutput = false;
    m_openGlRendering = false;
#ifndef Q_OS_WIN
    preferVulkanVideoOutput = false;
#endif
    return initializeInternal(windowId, false, preferVulkanVideoOutput);
}

bool PlayerController::initializeOpenGl(QWindow* surface)
{
    if (m_mpv) {
        return true;
    }
    if (!surface || surface->surfaceType() != QSurface::OpenGLSurface) {
        emit errorOccurred(QStringLiteral("Unable to attach libmpv: the video surface is not an OpenGL surface"));
        return false;
    }
    m_headlessAudioOutput = false;
    m_glSurface = surface;
    m_openGlRendering = true;
    const auto initialized = initializeInternal(0, false, false);
    if (!initialized) {
        m_openGlRendering = false;
        m_glSurface.clear();
    }
    return initialized;
}

bool PlayerController::initializeHeadless(bool enableAudioOutput)
{
    m_headlessAudioOutput = enableAudioOutput;
    m_openGlRendering = false;
    return initializeInternal(0, true, false);
}

bool PlayerController::initializeInternal(qintptr windowId, bool headless, bool preferVulkanVideoOutput)
{
    if (m_mpv) {
        return true;
    }

    m_windowId = windowId;
    m_headless = headless;
    m_automaticVideoOutput = true;
    m_pictureInPictureActive = false;
    m_hardwareSignature.clear();
    m_learnedVideoOutputApi.clear();
    resetVideoOutputSelection();
    // Qt application startup can change the C locale. libmpv requires C
    // numeric parsing even when the UI uses the user's regional settings.
    std::setlocale(LC_NUMERIC, "C");
    m_mpv = mpv_create();
    if (!m_mpv) {
        emit errorOccurred(QStringLiteral("Unable to create libmpv handle"));
        return false;
    }

    mpv_set_option_string(m_mpv, "terminal", "no");
#ifdef Q_OS_MACOS
    mpv_set_option_string(m_mpv, "force-window", "no");
#else
    mpv_set_option_string(m_mpv, "force-window", m_headless ? "no" : "yes");
#endif
    mpv_set_option_string(m_mpv, "idle", "yes");
    mpv_set_option_string(m_mpv, "keep-open", m_headless ? "no" : "yes");
    mpv_set_option_string(m_mpv, "input-default-bindings", "yes");
    // The desktop can supply its saved level before the native host exists.
    // Apply it on every new handle before any media can start playing.
    if (mpv_set_option_string(m_mpv, "volume", QByteArray::number(m_volume).constData()) < 0) {
        AppLogger::warning(QStringLiteral("player"), QStringLiteral("Unable to set initial playback volume"));
    }
    if (m_headless) {
        mpv_set_option_string(m_mpv, "vo", "null");
#ifdef Q_OS_MACOS
        // macOS runners provide CoreAudio; forcing ao=null there alters paused seek
        // rounding in Homebrew libmpv, whereas audio-fallback-to-null still protects
        // environments without an audio device.
        if (!m_headlessAudioOutput) {
            mpv_set_option_string(m_mpv, "ao", "null");
        } else {
            mpv_set_option_string(m_mpv, "audio-fallback-to-null", "yes");
        }
#else
        const bool offscreenPlatform = QGuiApplication::platformName() == QStringLiteral("offscreen");
        if (!m_headlessAudioOutput || offscreenPlatform) {
            mpv_set_option_string(m_mpv, "ao", "null");
        } else {
            mpv_set_option_string(m_mpv, "audio-fallback-to-null", "yes");
        }
#endif
    } else {
        configureSmoothVideoPlayback(m_mpv, m_liveStream, m_hardwareDecoding, m_smoothInterpolation, m_subtitleScale);
#ifdef Q_OS_WIN
        // Applies to the default D3D11 path and to the D3D11 fallback of the
        // Vulkan preference / in-place GPU API switch; Vulkan ignores it.
        m_hardwareSignature = configureD3D11Adapter(m_mpv);
#endif
        if (!preferVulkanVideoOutput) {
            // Automatic mode: start with the API previously measured as better
            // on this exact graphics configuration, if any.
            m_learnedVideoOutputApi = learnedVideoOutputApi(m_videoOutputMemory, m_hardwareSignature);
            const auto priorities = gpuApiPriorityList(m_learnedVideoOutputApi);
            if (!priorities.isEmpty()) {
                const auto result = mpv_set_option_string(m_mpv, "gpu-api", priorities.constData());
                if (result < 0) {
                    AppLogger::warning(QStringLiteral("player"),
                                       QStringLiteral("Unable to apply learned GPU API %1: %2")
                                           .arg(m_learnedVideoOutputApi, QString::fromUtf8(mpv_error_string(result))));
                    m_learnedVideoOutputApi.clear();
                } else {
                    AppLogger::info(QStringLiteral("player"),
                                    QStringLiteral("Automatic video output starts with learned %1 for this machine")
                                        .arg(videoOutputDisplayName(m_learnedVideoOutputApi)));
                }
            } else if (!m_hardwareSignature.isEmpty()) {
                AppLogger::info(QStringLiteral("player"),
                                QStringLiteral("Automatic video output has no learned API for this machine yet"));
            }
        }
        if (preferVulkanVideoOutput) {
            const auto result = mpv_set_option_string(m_mpv, "gpu-api", "vulkan,d3d11,opengl");
            if (result < 0) {
                AppLogger::warning(QStringLiteral("player"),
                                   QStringLiteral("Vulkan preference unavailable; using automatic video output: %1")
                                       .arg(QString::fromUtf8(mpv_error_string(result))));
            } else {
                m_automaticVideoOutput = false;
                AppLogger::info(QStringLiteral("player"),
                                QStringLiteral("Video output API preference: Vulkan, D3D11, OpenGL"));
            }
        }
    }
    const auto caBundle = TlsCertificateStore::ensureSystemCaBundle();
    if (caBundle) {
        const auto encodedPath = caBundle->toUtf8();
        const auto result = mpv_set_option_string(m_mpv, "tls-ca-file", encodedPath.constData());
        if (result < 0) {
            AppLogger::warning(QStringLiteral("player"),
                               QStringLiteral("Unable to configure libmpv system CA bundle: %1")
                                   .arg(QString::fromUtf8(mpv_error_string(result))));
        } else {
            AppLogger::info(QStringLiteral("player"), QStringLiteral("Configured libmpv with the system CA bundle"));
        }
    } else {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to prepare the libmpv system CA bundle: %1").arg(caBundle.error()));
    }
    const auto tlsVerifyOptionResult = mpv_set_option_string(m_mpv, "tls-verify", "yes");
    if (tlsVerifyOptionResult < 0) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to enable libmpv TLS certificate verification: %1")
                               .arg(QString::fromUtf8(mpv_error_string(tlsVerifyOptionResult))));
    }
    mpv_request_log_messages(m_mpv, "info");

    if (!m_headless && m_openGlRendering) {
        // Render API: libmpv never opens a window of its own and draws only
        // when renderOpenGlFrame() is called. See render.h, "Context and
        // handle lifecycle": vo=libmpv fails instead of falling back to a
        // standalone window if no render context exists.
        if (mpv_set_option_string(m_mpv, "vo", "libmpv") < 0) {
            emit errorOccurred(QStringLiteral("Unable to select the libmpv render API video output"));
            mpv_terminate_destroy(m_mpv);
            m_mpv = nullptr;
            return false;
        }
        // vo_libmpv cannot query the display refresh rate. Provide it so the
        // display-resample/interpolation profile keeps working.
        if (const auto* screen = m_glSurface ? m_glSurface->screen() : nullptr; screen && screen->refreshRate() > 1.0) {
            const auto fps = QByteArray::number(screen->refreshRate(), 'f', 3);
            if (mpv_set_option_string(m_mpv, "display-fps-override", fps.constData()) < 0) {
                AppLogger::warning(QStringLiteral("player"), QStringLiteral("Unable to set libmpv display refresh rate"));
            }
        }
    } else if (!m_headless) {
        auto wid = static_cast<int64_t>(m_windowId);
        if (mpv_set_option(m_mpv, "wid", MPV_FORMAT_INT64, &wid) < 0) {
            emit errorOccurred(QStringLiteral("Unable to attach libmpv to native window"));
            mpv_terminate_destroy(m_mpv);
            m_mpv = nullptr;
            return false;
        }
    }

    if (mpv_initialize(m_mpv) < 0) {
        emit errorOccurred(QStringLiteral("Unable to initialize libmpv"));
        mpv_terminate_destroy(m_mpv);
        m_mpv = nullptr;
        return false;
    }

    if (!m_headless && m_openGlRendering && !createOpenGlRenderContext()) {
        emit errorOccurred(QStringLiteral("Unable to create the libmpv OpenGL renderer"));
        mpv_terminate_destroy(std::exchange(m_mpv, nullptr));
        return false;
    }

    observeProperties();
    m_eventTimer.start();
    m_playbackMetricsTimer.start();
    // Log both the pinned build-time package and the actual runtime library:
    // Windows is byte-pinned through deps/libmpv.lock.json, while macOS/Linux
    // resolve libmpv (and its bundled FFmpeg) from rolling system packages, so
    // the runtime version string is what makes field reports traceable.
    QString runtimeVersion = QStringLiteral("unknown");
    if (const char* versionString = mpv_get_property_string(m_mpv, "mpv-version")) {
        runtimeVersion = QString::fromUtf8(versionString);
        mpv_free(const_cast<char*>(versionString));
    }
#ifndef VIBEPLAYER_MPV_BUILD_INFO
#define VIBEPLAYER_MPV_BUILD_INFO "libmpv build info unavailable"
#endif
    AppLogger::info(QStringLiteral("player"),
                    QStringLiteral("libmpv runtime %1 (%2; embedded FFmpeg follows this build)")
                        .arg(runtimeVersion, QStringLiteral(VIBEPLAYER_MPV_BUILD_INFO)));
    AppLogger::info(QStringLiteral("player"),
                    m_headless ? QStringLiteral("libmpv initialized for headless playback")
                    : m_openGlRendering ? QStringLiteral("libmpv initialized with the OpenGL render API")
                                        : QStringLiteral("libmpv initialized with window embedding"));
    return true;
}

bool PlayerController::createOpenGlRenderContext()
{
    if (!m_glSurface) {
        return false;
    }
    auto context = std::make_unique<QOpenGLContext>();
    context->setFormat(m_glSurface->requestedFormat());
    if (!context->create()) {
        AppLogger::warning(QStringLiteral("player"), QStringLiteral("Unable to create the OpenGL context for video"));
        return false;
    }
    // A host that is not on screen yet can reject a drawable on macOS. GL
    // resources are shared by the context, so an offscreen surface suffices.
    QOffscreenSurface offscreen;
    if (!context->makeCurrent(m_glSurface)) {
        offscreen.setFormat(context->format());
        offscreen.create();
        if (!context->makeCurrent(&offscreen)) {
            AppLogger::warning(QStringLiteral("player"), QStringLiteral("Unable to make the video OpenGL context current"));
            return false;
        }
    }

    mpv_opengl_init_params glInit {
        [](void* ctx, const char* name) -> void* {
            auto* glContext = static_cast<QOpenGLContext*>(ctx);
            return glContext ? reinterpret_cast<void*>(glContext->getProcAddress(name)) : nullptr;
        },
        context.get(),
    };
    char apiType[] = MPV_RENDER_API_TYPE_OPENGL;
    mpv_render_param params[] {
        { MPV_RENDER_PARAM_API_TYPE, apiType },
        { MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &glInit },
        { MPV_RENDER_PARAM_INVALID, nullptr },
    };
    mpv_render_context* renderContext = nullptr;
    const auto result = mpv_render_context_create(&renderContext, m_mpv, params);
    context->doneCurrent();
    if (result < 0 || !renderContext) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("mpv_render_context_create failed: %1")
                               .arg(QString::fromUtf8(mpv_error_string(result))));
        return false;
    }
    m_glContext = std::move(context);
    m_renderContext = renderContext;
    m_renderUpdateQueued = false;
    mpv_render_context_set_update_callback(m_renderContext, &PlayerController::onRenderUpdate, this);
    const auto format = m_glContext->format();
    AppLogger::info(QStringLiteral("player"),
                    QStringLiteral("Created libmpv OpenGL renderer (GL %1.%2)")
                        .arg(format.majorVersion())
                        .arg(format.minorVersion()));
    return true;
}

void PlayerController::onRenderUpdate(void* context)
{
    // Called on an arbitrary libmpv thread; no mpv_* calls are allowed here.
    auto* self = static_cast<PlayerController*>(context);
    if (self->m_renderUpdateQueued.exchange(true)) {
        return;
    }
    QMetaObject::invokeMethod(self, [self] {
        self->m_renderUpdateQueued = false;
        if (self->m_renderContext) {
            emit self->renderFrameRequested();
        }
    }, Qt::QueuedConnection);
}

void PlayerController::renderOpenGlFrame()
{
    if (!m_renderContext || !m_glContext || !m_glSurface || !m_glSurface->isExposed()) {
        return;
    }
    if (!m_glContext->makeCurrent(m_glSurface)) {
        AppLogger::warning(QStringLiteral("player"), QStringLiteral("Unable to make the video OpenGL context current"));
        return;
    }
    // Optional without MPV_RENDER_PARAM_ADVANCED_CONTROL; keeps the update
    // flags consumed so the next callback reflects only new frames.
    mpv_render_context_update(m_renderContext);
    const auto pixelSize = (QSizeF(m_glSurface->size()) * m_glSurface->devicePixelRatio()).toSize().expandedTo(QSize(1, 1));
    mpv_opengl_fbo fbo {
        static_cast<int>(m_glContext->defaultFramebufferObject()),
        pixelSize.width(),
        pixelSize.height(),
        0,
    };
    int flipY = 1;
    mpv_render_param params[] {
        { MPV_RENDER_PARAM_OPENGL_FBO, &fbo },
        { MPV_RENDER_PARAM_FLIP_Y, &flipY },
        { MPV_RENDER_PARAM_INVALID, nullptr },
    };
    const auto result = mpv_render_context_render(m_renderContext, params);
    if (result < 0) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("mpv_render_context_render failed: %1")
                               .arg(QString::fromUtf8(mpv_error_string(result))));
    }
    m_glContext->swapBuffers(m_glSurface);
    mpv_render_context_report_swap(m_renderContext);
}

void PlayerController::freeOpenGlRenderContext()
{
    if (!m_renderContext) {
        m_glContext.reset();
        m_glSurface.clear();
        return;
    }
    auto* renderContext = std::exchange(m_renderContext, nullptr);
    mpv_render_context_set_update_callback(renderContext, nullptr, nullptr);
    // render.h: the context must be current while the renderer is freed.
    // Fall back to an offscreen surface when the host window is already gone.
    QOffscreenSurface offscreen;
    auto current = m_glContext && m_glSurface && m_glSurface->handle() && m_glContext->makeCurrent(m_glSurface);
    if (!current && m_glContext) {
        offscreen.setFormat(m_glContext->format());
        offscreen.create();
        current = m_glContext->makeCurrent(&offscreen);
    }
    if (!current) {
        AppLogger::warning(QStringLiteral("player"), QStringLiteral("Freeing the libmpv renderer without a current OpenGL context"));
    }
    mpv_render_context_free(renderContext);
    if (current) {
        m_glContext->doneCurrent();
    }
    m_glContext.reset();
    m_glSurface.clear();
    AppLogger::info(QStringLiteral("player"), QStringLiteral("Released libmpv OpenGL renderer"));
}

void PlayerController::applyVideoTimingProfile()
{
    if (!m_mpv || m_headless) return;
#ifdef Q_OS_WIN
    const auto simpleTiming = m_liveStream || m_pictureInPictureActive || !m_smoothInterpolation;
#else
    const auto simpleTiming = m_liveStream || !m_smoothInterpolation;
#endif
    for (const auto& [name, value] : std::initializer_list<std::pair<const char*, const char*>> {
             {"video-sync", simpleTiming ? "audio" : "display-resample"},
             {"interpolation", simpleTiming ? "no" : "yes"}}) {
#ifdef Q_OS_MACOS
        const char* option = value;
        const auto result = mpv_set_property_async(m_mpv, liveOptionReply, name, MPV_FORMAT_STRING, &option);
#else
        const auto result = mpv_set_property_string(m_mpv, name, value);
#endif
        if (result < 0) AppLogger::warning(QStringLiteral("player"),
            QStringLiteral("Unable to set video timing option %1: %2")
                .arg(QString::fromLatin1(name), QString::fromUtf8(mpv_error_string(result))));
    }
}

void PlayerController::applyVideoAspectMode()
{
    if (!m_mpv || m_headless) return;
    double panscan = m_videoAspectMode == QStringLiteral("fill") ? 1.0 : 0.0;
    const char* aspect = "no";
    if (m_videoAspectMode == QStringLiteral("16:9")) {
        aspect = "16:9";
    } else if (m_videoAspectMode == QStringLiteral("4:3")) {
        aspect = "4:3";
    }
    if (const auto status = mpv_set_property(m_mpv, "panscan", MPV_FORMAT_DOUBLE, &panscan); status < 0) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to set panscan: %1").arg(QString::fromUtf8(mpv_error_string(status))));
    }
    if (const auto status = mpv_set_property_string(m_mpv, "video-aspect-override", aspect); status < 0) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to set video-aspect-override: %1").arg(QString::fromUtf8(mpv_error_string(status))));
    }
}

void PlayerController::applyPlaybackOptionsToHandle()
{
    if (!m_mpv || m_headless) return;
    applyVideoAspectMode();
    if (const auto status = mpv_set_property_string(m_mpv, "loop-file", m_loopFile ? "inf" : "no"); status < 0) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to set loop-file: %1").arg(QString::fromUtf8(mpv_error_string(status))));
    }
    double scale = m_subtitleScale;
    mpv_set_property(m_mpv, "sub-scale", MPV_FORMAT_DOUBLE, &scale);
    double subDelay = m_subtitleDelay;
    mpv_set_property(m_mpv, "sub-delay", MPV_FORMAT_DOUBLE, &subDelay);
    double audioDelay = m_audioDelay;
    mpv_set_property(m_mpv, "audio-delay", MPV_FORMAT_DOUBLE, &audioDelay);
}

void PlayerController::setHardwareDecoding(bool enabled)
{
    if (m_hardwareDecoding == enabled) return;
    m_hardwareDecoding = enabled;
    if (m_mpv && !m_headless) {
        const auto value = enabled ? "auto" : "no";
        const auto status = mpv_set_property_string(m_mpv, "hwdec", value);
        if (status < 0) {
            AppLogger::warning(QStringLiteral("player"),
                               QStringLiteral("Unable to update hwdec: %1").arg(QString::fromUtf8(mpv_error_string(status))));
        }
    }
    emit playbackOptionsChanged();
}

void PlayerController::setSmoothInterpolation(bool enabled)
{
    if (m_smoothInterpolation == enabled) return;
    m_smoothInterpolation = enabled;
    applyVideoTimingProfile();
    emit playbackOptionsChanged();
}

void PlayerController::setVideoAspectMode(const QString& mode)
{
    const auto normalized = normalizedVideoAspectMode(mode);
    if (m_videoAspectMode == normalized) return;
    m_videoAspectMode = normalized;
    applyVideoAspectMode();
    emit playbackOptionsChanged();
}

void PlayerController::setLoopFile(bool enabled)
{
    if (m_loopFile == enabled) return;
    m_loopFile = enabled;
    if (m_mpv && !m_headless) {
        const auto status = mpv_set_property_string(m_mpv, "loop-file", enabled ? "inf" : "no");
        if (status < 0) {
            AppLogger::warning(QStringLiteral("player"),
                               QStringLiteral("Unable to update loop-file: %1").arg(QString::fromUtf8(mpv_error_string(status))));
        }
    }
    emit playbackOptionsChanged();
}

void PlayerController::setSubtitleScale(double scale)
{
    if (!std::isfinite(scale)) return;
    const auto normalized = std::clamp(std::round(scale * 20.0) / 20.0, 0.6, 2.0);
    if (std::abs(m_subtitleScale - normalized) < 0.005) return;
    m_subtitleScale = normalized;
    if (m_mpv && !m_headless) {
        double value = m_subtitleScale;
        const auto status = mpv_set_property(m_mpv, "sub-scale", MPV_FORMAT_DOUBLE, &value);
        if (status < 0) {
            AppLogger::warning(QStringLiteral("player"),
                               QStringLiteral("Unable to update sub-scale: %1").arg(QString::fromUtf8(mpv_error_string(status))));
        }
    }
    emit playbackOptionsChanged();
}

void PlayerController::setSubtitleDelay(double seconds)
{
    if (!std::isfinite(seconds)) return;
    const auto normalized = std::clamp(std::round(seconds * 10.0) / 10.0, -30.0, 30.0);
    if (std::abs(m_subtitleDelay - normalized) < 0.01) return;
    m_subtitleDelay = normalized;
    if (m_mpv && !m_headless) {
        double value = m_subtitleDelay;
        const auto status = mpv_set_property(m_mpv, "sub-delay", MPV_FORMAT_DOUBLE, &value);
        if (status < 0) {
            AppLogger::warning(QStringLiteral("player"),
                               QStringLiteral("Unable to update sub-delay: %1").arg(QString::fromUtf8(mpv_error_string(status))));
        }
    }
    emit playbackOptionsChanged();
}

void PlayerController::setAudioDelay(double seconds)
{
    if (!std::isfinite(seconds)) return;
    const auto normalized = std::clamp(std::round(seconds * 10.0) / 10.0, -30.0, 30.0);
    if (std::abs(m_audioDelay - normalized) < 0.01) return;
    m_audioDelay = normalized;
    if (m_mpv && !m_headless) {
        double value = m_audioDelay;
        const auto status = mpv_set_property(m_mpv, "audio-delay", MPV_FORMAT_DOUBLE, &value);
        if (status < 0) {
            AppLogger::warning(QStringLiteral("player"),
                               QStringLiteral("Unable to update audio-delay: %1").arg(QString::fromUtf8(mpv_error_string(status))));
        }
    }
    emit playbackOptionsChanged();
}

void PlayerController::setLiveStream(bool enabled)
{
    if (m_liveStream == enabled) return;
    m_liveStream = enabled;
    // QML bindings may arrive after source initialization. Apply the same mode
    // to an existing handle, and restore the VOD profile when leaving IPTV.
    applyVideoTimingProfile();
}

void PlayerController::setPictureInPictureActive(bool active)
{
    if (m_pictureInPictureActive == active) return;
    m_pictureInPictureActive = active;
    m_videoOutputSelector.interrupt();
    if (!m_mpv || m_headless) return;

#ifdef Q_OS_WIN
    if (active) {
        // Cancel any in-flight automatic API trial so PiP transitions never
        // mutate the learned per-machine backend preference.
        m_trialSwitchPending = false;
        m_trialSwitchElapsed.invalidate();
        const auto currentApi = videoOutputApiForContext(currentGpuContext(m_mpv));
        const auto vulkanActiveOrPending = currentApi == QStringLiteral("vulkan")
            || (currentApi.isEmpty()
                && (m_learnedVideoOutputApi == QStringLiteral("vulkan") || !m_automaticVideoOutput));
        if (vulkanActiveOrPending) {
            AppLogger::info(QStringLiteral("player"),
                            QStringLiteral("Switching Windows PiP video output from Vulkan to D3D11 before reparenting"));
            const auto status = mpv_set_property_string(m_mpv, "file-local-options/gpu-api", "d3d11,opengl");
            if (status < 0) {
                AppLogger::warning(QStringLiteral("player"),
                                   QStringLiteral("Unable to switch active file to D3D11 for PiP: %1")
                                       .arg(QString::fromUtf8(mpv_error_string(status))));
            }
        }
    }
    applyVideoTimingProfile();
#endif
}

bool PlayerController::paused() const
{
    return m_paused;
}

bool PlayerController::loading() const
{
    return m_loading;
}

bool PlayerController::buffering() const
{
    return m_buffering;
}

int PlayerController::bufferingProgress() const
{
    return m_bufferingProgress;
}

bool PlayerController::seeking() const
{
    return m_seeking;
}

double PlayerController::position() const
{
    return m_position;
}

double PlayerController::duration() const
{
    return m_duration;
}

int PlayerController::volume() const
{
    return m_volume;
}

double PlayerController::speed() const
{
    return m_speed;
}

QString PlayerController::videoResolution() const
{
    return m_videoResolution;
}

QString PlayerController::videoCodec() const
{
    return m_videoCodec;
}

QString PlayerController::videoFrameRate() const
{
    return m_videoFrameRate;
}

QString PlayerController::videoBitrate() const
{
    return m_videoBitrate;
}

QString PlayerController::audioTitle() const
{
    return m_audioTitle;
}

QString PlayerController::audioArtist() const
{
    return m_audioArtist;
}

QString PlayerController::audioAlbum() const
{
    return m_audioAlbum;
}

QString PlayerController::audioGenre() const
{
    return m_audioGenre;
}

QString PlayerController::audioDate() const
{
    return m_audioDate;
}

QString PlayerController::audioTrack() const
{
    return m_audioTrack;
}

QUrl PlayerController::audioCoverUrl() const
{
    return m_audioCoverUrl;
}

double PlayerController::cacheDurationSeconds() const
{
    return m_cacheDurationSeconds;
}

double PlayerController::currentFrameRate() const
{
    return m_currentFrameRate;
}

qint64 PlayerController::networkSpeedBytesPerSecond() const
{
    return m_networkSpeedBytesPerSecond;
}

TrackListModel* PlayerController::subtitleTracks()
{
    return &m_subtitleTracks;
}

TrackListModel* PlayerController::audioTracks()
{
    return &m_audioTracks;
}

void PlayerController::playUrl(const QString& url,
                               double startSeconds,
                               const QString& httpUsername,
                               const QString& httpPassword,
                               bool allowInsecureTls,
                               int preferredSubtitleStreamIndex,
                               bool localEncryptedPlayback)
{
    if (!m_mpv || url.isEmpty()) {
        const auto message = !m_mpv ? QStringLiteral("The player is not initialized") : QStringLiteral("The playback URL is empty");
        m_loading = false;
        emit playbackStateChanged();
        emit errorOccurred(message);
        return;
    }
    if (allowInsecureTls) {
        // A self-signed exception belongs to the validating Qt proxy. libmpv's
        // tls-verify=no would also waive host-name and validity checks.
        emit errorOccurred(QStringLiteral("Self-signed HTTPS playback requires the validated playback proxy"));
        return;
    }
    m_stopRequested = false;
    resetVideoOutputSelection();
    // Reset per-video overrides (aspect, loop, A/V sync delays) on each new file
    // while keeping persistent user preferences (hwdec, interpolation, sub scale).
    const bool perFileOptionsReset = m_videoAspectMode != QStringLiteral("fit")
        || m_loopFile || std::abs(m_subtitleDelay) >= 0.01 || std::abs(m_audioDelay) >= 0.01;
    if (perFileOptionsReset) {
        m_videoAspectMode = QStringLiteral("fit");
        m_loopFile = false;
        m_subtitleDelay = 0.0;
        m_audioDelay = 0.0;
        applyPlaybackOptionsToHandle();
        emit playbackOptionsChanged();
    }
    m_preferredSubtitleStreamIndex = std::max(-1, preferredSubtitleStreamIndex);
    m_preferredSubtitleSelectionApplied = m_preferredSubtitleStreamIndex < 0;
    m_preferredSubtitleFileLoaded = false;
    const auto subtitleResetResult = mpv_set_property_string(m_mpv, "sid", "auto");
    if (subtitleResetResult < 0) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to reset libmpv subtitle selection: %1")
                               .arg(QString::fromUtf8(mpv_error_string(subtitleResetResult))));
    }
    QByteArray authorizationHeader;
    if (!httpUsername.isEmpty()) {
        auto credentials = httpUsername.toUtf8();
        credentials += ':';
        credentials += httpPassword.toUtf8();
        authorizationHeader = QByteArrayLiteral("Authorization: Basic ") + credentials.toBase64();
        credentials.fill('\0');
    }
    const auto authHeaderResult = mpv_set_property_string(m_mpv,
                                                          "options/http-header-fields",
                                                          authorizationHeader.constData());
    authorizationHeader.fill('\0');
    if (authHeaderResult < 0) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to update libmpv HTTP authentication headers: %1")
                               .arg(QString::fromUtf8(mpv_error_string(authHeaderResult))));
        emit errorOccurred(QStringLiteral("Unable to configure playback HTTP authentication"));
        return;
    }
    const auto tlsVerifyResult = mpv_set_property_string(
        m_mpv, "options/tls-verify", "yes");
    if (tlsVerifyResult < 0) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to update libmpv TLS verification mode: %1")
                               .arg(QString::fromUtf8(mpv_error_string(tlsVerifyResult))));
        emit errorOccurred(QStringLiteral("Unable to configure playback TLS verification"));
        return;
    }
    int pauseFlag = 0;
    if (!setProperty("pause", MPV_FORMAT_FLAG, &pauseFlag)) return;
    const QByteArray encoded = url.toUtf8();
    const auto mediaUrl = QUrl::fromUserInput(url, {}, QUrl::AssumeLocalFile);
    m_networkPlayback = mediaUrl.isValid() && !mediaUrl.isLocalFile() && !mediaUrl.scheme().isEmpty();
    updateVideoInfo({}, {}, {}, {});
    setAudioMetadata({}, {}, {}, {}, {}, {});
    resetAudioCover();
    updateCacheDuration(-1.0);
    updatePlaybackMetrics(-1.0, -1);
    m_paused = false;
    m_position = 0.0;
    m_duration = 0.0;
    m_loading = true;
#ifdef Q_OS_MACOS
    m_waitingForVideoOutput = !m_headless;
#endif
    m_buffering = false;
    m_bufferingWithoutInput.invalidate();
    m_seeking = false;
    m_bufferingProgress = 0;
    emit playbackStateChanged();
    QByteArrayList fileOptions;
    if (localEncryptedPlayback) {
        // Local encrypted HLS travels through localhost HTTP, so mpv's auto
        // cache otherwise prefetches it as a remote stream. Per-file options
        // are restored by mpv when playback ends or is replaced.
        fileOptions = { "demuxer-max-bytes=64MiB", "demuxer-max-back-bytes=8MiB",
                        "demuxer-donate-buffer=no", "cache-secs=8" };
    }
    if (!m_liveStream && !localEncryptedPlayback
        && (mediaUrl.scheme() == QStringLiteral("http") || mediaUrl.scheme() == QStringLiteral("https"))) {
        fileOptions.append(QByteArrayLiteral("network-timeout=15"));
    }
#ifdef Q_OS_WIN
    if (!m_headless && m_pictureInPictureActive) {
        // Keep subsequent files loaded while already in PiP off Vulkan (winvk).
        fileOptions.append(QByteArrayLiteral("gpu-api=[d3d11,opengl]"));
    } else
#endif
    if (!m_headless && m_automaticVideoOutput && !m_learnedVideoOutputApi.isEmpty()) {
        // The API learned during this session applies from the next file on;
        // the global option was only set when libmpv was initialized. mpv
        // reads a bracketed value as one item of the per-file option list.
        fileOptions.append(QByteArrayLiteral("gpu-api=[") + gpuApiPriorityList(m_learnedVideoOutputApi) + ']');
    }
    if (std::isfinite(startSeconds) && startSeconds > 0.0) {
        fileOptions.append(QByteArrayLiteral("start=") + QByteArray::number(startSeconds, 'f', 3));
    }
    bool requested = false;
    QString requestError;
    if (!fileOptions.isEmpty()) {
        // mpv 0.38 inserted a positional index before options. Named arguments
        // work with both 0.37 (Ubuntu 24.04) and newer runtimes. The command key
        // "name" is also supported by 0.37, unlike the newer "_name" spelling.
        QByteArrayList names { "name", "url", "flags", "options" };
        QByteArrayList arguments { "loadfile", encoded, "replace", fileOptions.join(',') };
        std::array<char*, 4> keys {};
        std::array<mpv_node, 4> values {};
        for (std::size_t index = 0; index < values.size(); ++index) {
            keys[index] = names[index].data();
            values[index].format = MPV_FORMAT_STRING;
            values[index].u.string = arguments[index].data();
        }
        mpv_node_list list { .num = static_cast<int>(values.size()), .values = values.data(), .keys = keys.data() };
        mpv_node args { .u = { .list = &list }, .format = MPV_FORMAT_NODE_MAP };
        const auto status = mpv_command_node(m_mpv, &args, nullptr);
        requested = status >= 0;
        if (!requested) {
            requestError = QString::fromUtf8(mpv_error_string(status));
        }
    } else {
        const char* args[] = { "loadfile", encoded.constData(), "replace", nullptr };
        const auto status = mpv_command(m_mpv, args);
        requested = status >= 0;
        if (!requested) requestError = QString::fromUtf8(mpv_error_string(status));
    }
    if (!requested) {
        m_waitingForVideoOutput = false;
        m_networkStatsActive = false;
        m_loading = false;
        emit playbackStateChanged();
        emit errorOccurred(QStringLiteral("Playback failed: %1").arg(requestError));
        emit playbackEnded(0.0, false, true);
    } else {
        // loadfile replaces the playlist synchronously, while file events arrive later.
        // An old END_FILE must not fail the new IPTV route during a manual switch.
        int64_t requestedEntry = -1;
        m_requestedPlaylistEntryId = m_liveStream && mpv_get_property(m_mpv, "playlist/0/id", MPV_FORMAT_INT64, &requestedEntry) >= 0
            ? requestedEntry : -1;
        m_networkStatsActive = true;
        m_networkSampleElapsed.restart();
    }
    AppLogger::info(QStringLiteral("player"), QStringLiteral("Playback requested"));
}

void PlayerController::pause()
{
    if (!m_mpv) {
        return;
    }
    int flag = 1;
    setProperty("pause", MPV_FORMAT_FLAG, &flag);
}

void PlayerController::resume()
{
    if (!m_mpv) {
        return;
    }
    int flag = 0;
    setProperty("pause", MPV_FORMAT_FLAG, &flag);
}

void PlayerController::togglePause()
{
    if (!m_mpv) {
        return;
    }
    const char* args[] = { "cycle", "pause", nullptr };
    command(args);
}

void PlayerController::stop()
{
    if (!m_mpv) {
        return;
    }
    const char* args[] = { "stop", nullptr };
    m_stopRequested = true;
#ifdef Q_OS_MACOS
    if (!m_headless) {
        const auto status = mpv_command_async(m_mpv, 0, args);
        if (status < 0) emit errorOccurred(QString::fromUtf8(mpv_error_string(status)));
    } else
#endif
    {
        command(args);
    }
    m_networkStatsActive = false;
    m_activePlaylistEntryId = -1;
    m_requestedPlaylistEntryId = -1;
    resetPlaybackState();
}

void PlayerController::shutdown()
{
    if (!m_mpv) return;
    ++m_handleGeneration;
    m_eventTimer.stop();
    m_playbackMetricsTimer.stop();
    m_networkStatsActive = false;
    m_activePlaylistEntryId = -1;
    m_requestedPlaylistEntryId = -1;
    auto* handle = std::exchange(m_mpv, nullptr);
    // render.h: the render context must be freed before the core is destroyed.
    freeOpenGlRenderContext();
#ifdef Q_OS_MACOS
    if (!m_headless && QCoreApplication::instance() && QThread::currentThread() == QCoreApplication::instance()->thread()) {
        auto teardown = std::async(std::launch::async, mpv_terminate_destroy, handle);
        while (teardown.wait_for(std::chrono::milliseconds(5)) != std::future_status::ready) {
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        }
        teardown.get();
    } else {
        mpv_terminate_destroy(handle);
    }
#elif defined(Q_OS_WIN)
    // The Windows audio backend can call CoUninitialize on the thread that
    // destroys the handle. Isolate both stop and teardown from Qt's UI
    // apartment and join before the caller releases the native video host.
    std::thread teardown([handle] {
        mpv_command_string(handle, "stop");
        mpv_terminate_destroy(handle);
    });
    teardown.join();
#else
    mpv_command_string(handle, "stop");
    mpv_terminate_destroy(handle);
#endif
    m_stopRequested = false;
    m_pictureInPictureActive = false;
    resetPlaybackState();
}

void PlayerController::seekRelative(double seconds)
{
    if (!m_mpv || !std::isfinite(seconds)) {
        if (m_mpv) {
            AppLogger::warning(QStringLiteral("player"), QStringLiteral("Rejected a non-finite relative seek"));
        }
        return;
    }
    const QByteArray offset = QByteArray::number(seconds, 'f', 2);
    const char* args[] = { "seek", offset.constData(), "relative", "exact", nullptr };
    command(args);
}

void PlayerController::seekAbsolute(double seconds)
{
    if (!m_mpv || !std::isfinite(seconds)) {
        if (m_mpv) {
            AppLogger::warning(QStringLiteral("player"), QStringLiteral("Rejected a non-finite absolute seek"));
        }
        return;
    }
    const auto clamped = std::max(0.0, seconds);
    const QByteArray target = QByteArray::number(clamped, 'f', 2);
    const char* args[] = { "seek", target.constData(), "absolute+exact", nullptr };
    command(args);
}

void PlayerController::setVolume(int volume)
{
    const int normalized = std::clamp(volume, 0, 100);
    if (m_volume == normalized) return;
    if (m_mpv) {
        double value = normalized;
        if (!setProperty("volume", MPV_FORMAT_DOUBLE, &value)) return;
    }
    // Publish synchronously so stopping immediately after a drag keeps the last value.
    m_volume = normalized;
    emit volumeChanged();
}

void PlayerController::setSpeed(double speed)
{
    if (!m_mpv || !std::isfinite(speed)) {
        if (m_mpv) {
            AppLogger::warning(QStringLiteral("player"), QStringLiteral("Rejected a non-finite playback speed"));
        }
        return;
    }
    auto value = std::clamp(speed, 0.5, 5.0);
    setProperty("speed", MPV_FORMAT_DOUBLE, &value);
}

void PlayerController::loadExternalSubtitle(const QString& filePath)
{
    if (!m_mpv) {
        emit errorOccurred(QStringLiteral("The player is not ready to load subtitles"));
        return;
    }

    const QFileInfo fileInfo(filePath);
    const auto canonicalPath = fileInfo.canonicalFilePath();
    if (canonicalPath.isEmpty() || !fileInfo.isFile() || !fileInfo.isReadable()) {
        emit errorOccurred(QStringLiteral("The subtitle file is unavailable or unreadable"));
        AppLogger::warning(QStringLiteral("player"), QStringLiteral("Rejected an unavailable external subtitle file"));
        return;
    }

    const auto encodedPath = canonicalPath.toUtf8();
    auto title = fileInfo.completeBaseName().toUtf8();
    if (title.isEmpty()) {
        title = fileInfo.fileName().toUtf8();
    }
    const char* args[] = { "sub-add", encodedPath.constData(), "select", title.constData(), nullptr };
    const auto status = mpv_command_async(m_mpv, externalSubtitleCommandReply, args);
    if (status < 0) {
        const auto error = QString::fromUtf8(mpv_error_string(status));
        emit errorOccurred(QStringLiteral("Unable to load external subtitle: %1").arg(error));
        AppLogger::warning(QStringLiteral("player"), QStringLiteral("Unable to queue external subtitle loading: %1").arg(error));
        return;
    }
    AppLogger::info(QStringLiteral("player"), QStringLiteral("External subtitle loading requested"));
}

void PlayerController::selectSubtitleTrack(int row)
{
    if (!m_mpv) {
        return;
    }

    if (row < 0) {
        qint64 id = -1;
        if (setProperty("sid", MPV_FORMAT_INT64, &id)) m_preferredSubtitleSelectionApplied = true;
        return;
    }

    const auto* track = m_subtitleTracks.trackAt(row);
    if (!track) {
        return;
    }
    qint64 id = track->id;
    if (setProperty("sid", MPV_FORMAT_INT64, &id)) m_preferredSubtitleSelectionApplied = true;
}

void PlayerController::selectAudioTrack(int row)
{
    if (!m_mpv) {
        return;
    }

    const auto* track = m_audioTracks.trackAt(row);
    if (!track) {
        return;
    }
    qint64 id = track->id;
    setProperty("aid", MPV_FORMAT_INT64, &id);
}

void PlayerController::observeProperties()
{
    if (!m_mpv) {
        return;
    }
    const auto observe = [this](quint64 id, const char* name, mpv_format format) {
        const auto status = mpv_observe_property(m_mpv, id, name, format);
        if (status < 0) AppLogger::warning(QStringLiteral("player"),
            QStringLiteral("Unable to observe playback property %1: %2")
                .arg(QString::fromLatin1(name), QString::fromUtf8(mpv_error_string(status))));
    };
    observe(propertyTimePos, "time-pos", MPV_FORMAT_DOUBLE);
    observe(propertyDuration, "duration", MPV_FORMAT_DOUBLE);
    observe(propertyPause, "pause", MPV_FORMAT_FLAG);
    observe(propertyVolume, "volume", MPV_FORMAT_DOUBLE);
    observe(propertySpeed, "speed", MPV_FORMAT_DOUBLE);
    observe(propertyTrackList, "track-list", MPV_FORMAT_NODE);
    observe(propertyPausedForCache, "paused-for-cache", MPV_FORMAT_FLAG);
    observe(propertyCacheBufferingState, "cache-buffering-state", MPV_FORMAT_INT64);
    observe(propertySeeking, "seeking", MPV_FORMAT_FLAG);
    observe(propertyIdleActive, "idle-active", MPV_FORMAT_FLAG);
    observe(propertyDemuxerCacheDuration, "demuxer-cache-duration", MPV_FORMAT_DOUBLE);
    observe(propertyDemuxerCacheTime, "demuxer-cache-time", MPV_FORMAT_DOUBLE);
    observe(propertyMetadata, "metadata", MPV_FORMAT_NODE);
}

void PlayerController::processEvents()
{
    if (!m_mpv) {
        return;
    }

    const auto generation = m_handleGeneration;
    while (m_mpv && m_handleGeneration == generation) {
        const auto* next = mpv_wait_event(m_mpv, 0.0);
        if (!next || next->event_id == MPV_EVENT_NONE) break;
        // Signals may synchronously shut down the player. The event header and
        // end-file payload must survive destruction of libmpv's event storage.
        const auto eventValue = *next;
        const auto* event = &eventValue;
        if (m_liveStream && m_requestedPlaylistEntryId >= 0 &&
            m_activePlaylistEntryId != m_requestedPlaylistEntryId &&
            (event->event_id == MPV_EVENT_PROPERTY_CHANGE || event->event_id == MPV_EVENT_FILE_LOADED ||
             event->event_id == MPV_EVENT_VIDEO_RECONFIG || event->event_id == MPV_EVENT_PLAYBACK_RESTART)) continue;

        if (event->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            const auto* property = static_cast<mpv_event_property*>(event->data);
            if (property) {
                handlePropertyChange(property->name, property->format, property->data);
            }
        } else if (event->event_id == MPV_EVENT_SET_PROPERTY_REPLY && event->reply_userdata == liveOptionReply) {
            if (event->error < 0) AppLogger::warning(QStringLiteral("player"),
                QStringLiteral("Unable to apply live playback mode: %1").arg(QString::fromUtf8(mpv_error_string(event->error))));
        } else if (event->event_id == MPV_EVENT_COMMAND_REPLY && m_audioCoverRequest != 0 &&
                   event->reply_userdata == m_audioCoverRequest) {
            m_audioCoverRequest = 0;
            if (event->error < 0) {
                handleAudioCoverCaptureFailure(QString::fromUtf8(mpv_error_string(event->error)));
            } else if (const auto* reply = static_cast<const mpv_event_command*>(event->data)) {
                // Borrowed event data is valid only until the next mpv_wait_event.
                receiveAudioCover(reply->result);
            } else {
                handleAudioCoverCaptureFailure(QStringLiteral("missing screenshot reply"));
            }
        } else if (event->event_id == MPV_EVENT_COMMAND_REPLY &&
                   event->reply_userdata == externalSubtitleCommandReply) {
            if (event->error < 0) {
                const auto error = QString::fromUtf8(mpv_error_string(event->error));
                emit errorOccurred(QStringLiteral("Unable to load external subtitle: %1").arg(error));
                AppLogger::warning(QStringLiteral("player"), QStringLiteral("External subtitle loading failed: %1").arg(error));
            } else {
                updateTracks();
                AppLogger::info(QStringLiteral("player"), QStringLiteral("External subtitle loaded"));
            }
        } else if (event->event_id == MPV_EVENT_LOG_MESSAGE) {
            const auto* message = static_cast<mpv_event_log_message*>(event->data);
            if (message && message->level && message->prefix && message->text) {
                const auto logText = QString::fromUtf8(message->text).trimmed();
                if (!logText.isEmpty()) {
                    AppLogger::info(QStringLiteral("mpv"),
                                    QStringLiteral("[%1/%2] %3")
                                        .arg(QString::fromUtf8(message->level),
                                             QString::fromUtf8(message->prefix),
                                             safeMpvLogText(logText)));
                }
            }
        } else if (event->event_id == MPV_EVENT_START_FILE) {
            const auto* startFile = static_cast<mpv_event_start_file*>(event->data);
            if (m_liveStream && startFile && m_requestedPlaylistEntryId >= 0 &&
                startFile->playlist_entry_id != m_requestedPlaylistEntryId) continue;
            m_activePlaylistEntryId = startFile ? startFile->playlist_entry_id : -1;
            if (!m_stopRequested) {
                m_loading = true;
                m_buffering = false;
                m_seeking = false;
                m_bufferingProgress = 0;
                m_position = 0.0;
                m_duration = 0.0;
                m_networkStatsActive = true;
                m_networkSampleElapsed.restart();
                updatePlaybackMetrics(-1.0, -1);
                emit playbackStateChanged();
            }
        } else if (event->event_id == MPV_EVENT_END_FILE) {
            const auto endFileValue = event->data
                ? std::optional<mpv_event_end_file>(*static_cast<mpv_event_end_file*>(event->data)) : std::nullopt;
            const auto* endFile = endFileValue ? &*endFileValue : nullptr;
            if (m_liveStream && endFile && m_requestedPlaylistEntryId >= 0 &&
                endFile->playlist_entry_id != m_requestedPlaylistEntryId) continue;
            const auto finalPosition = m_position;
            auto failed = false;
            const auto supersededEntry = endFile && m_activePlaylistEntryId >= 0 &&
                endFile->playlist_entry_id != m_activePlaylistEntryId;
            const auto replacementInProgress = endFile &&
                endFile->reason == MPV_END_FILE_REASON_STOP && !m_stopRequested &&
                (m_loading || supersededEntry);
            if (endFile) {
                const auto reason = endFileReasonName(endFile->reason);
                if (endFile->reason == MPV_END_FILE_REASON_ERROR) {
                    failed = true;
                    const auto error = QString::fromUtf8(mpv_error_string(endFile->error));
                    AppLogger::warning(QStringLiteral("player"),
                                       QStringLiteral("libmpv ended file with error: %1").arg(error));
                    emit errorOccurred(QStringLiteral("Playback failed: %1").arg(error));
                } else {
                    AppLogger::info(QStringLiteral("player"),
                                    QStringLiteral("libmpv ended file, reason=%1").arg(reason));
                }
            }
            if (!replacementInProgress) {
                m_networkStatsActive = false;
                m_waitingForVideoOutput = false;
                m_activePlaylistEntryId = -1;
                resetVideoOutputSelection();
            }
            m_position = 0.0;
            if (!replacementInProgress) {
                m_loading = false;
            }
            m_buffering = false;
            m_bufferingWithoutInput.invalidate();
            m_seeking = false;
            m_bufferingProgress = 0;
            updateCacheDuration(-1.0);
            updatePlaybackMetrics(-1.0, -1);
            emit playbackStateChanged();
            const auto reachedEnd = endFile && endFile->reason == MPV_END_FILE_REASON_EOF;
            if (endFile && endFile->reason == MPV_END_FILE_REASON_STOP) {
                m_stopRequested = false;
            }
            emit playbackEnded(finalPosition, reachedEnd, failed);
        } else if (event->event_id == MPV_EVENT_FILE_LOADED ||
                   event->event_id == MPV_EVENT_VIDEO_RECONFIG ||
                   event->event_id == MPV_EVENT_PLAYBACK_RESTART) {
            AppLogger::info(QStringLiteral("player"), QStringLiteral("libmpv playback event %1").arg(static_cast<int>(event->event_id)));
            const auto requiresVideoOutputRefresh = event->event_id == MPV_EVENT_FILE_LOADED ||
                                                    event->event_id == MPV_EVENT_VIDEO_RECONFIG;
            if (event->event_id == MPV_EVENT_FILE_LOADED) {
                m_preferredSubtitleFileLoaded = true;
            }
            if (event->event_id == MPV_EVENT_PLAYBACK_RESTART) {
                m_waitingForVideoOutput = false;
            }
            updateTracks();
            if (event->event_id == MPV_EVENT_FILE_LOADED && !m_waitingForVideoOutput) {
                updateAudioMetadata();
            }
            if (event->event_id == MPV_EVENT_VIDEO_RECONFIG ||
                event->event_id == MPV_EVENT_PLAYBACK_RESTART) {
                captureAudioCover();
            }
            if (event->event_id == MPV_EVENT_FILE_LOADED || event->event_id == MPV_EVENT_PLAYBACK_RESTART) {
                m_loading = false;
                emit playbackStateChanged();
            }
            if (event->event_id == MPV_EVENT_PLAYBACK_RESTART) {
                if (m_trialSwitchPending) finishVideoOutputSwitch();
                m_videoOutputSelector.interrupt();
                emit playbackRestarted();
            }
            if (requiresVideoOutputRefresh) {
                emit videoOutputChanged();
            }
        }
    }
}

void PlayerController::samplePlaybackMetrics()
{
    if (!m_mpv || !m_networkStatsActive || m_waitingForVideoOutput) {
        return;
    }
    if (!m_networkSampleElapsed.isValid()) {
        m_networkSampleElapsed.start();
        return;
    }

    const auto elapsedMs = m_networkSampleElapsed.restart();
    if (elapsedMs <= 0) {
        return;
    }

    double frameRate = -1.0;
    if (!m_headless) {
        double measuredFrameRate = 0.0;
        if (mpv_get_property(m_mpv, "estimated-vf-fps", MPV_FORMAT_DOUBLE, &measuredFrameRate) >= 0) {
            frameRate = measuredFrameRate;
        }
    }

    int64_t bytesPerSecond = -1;
    const auto cacheSpeedStatus = mpv_get_property(m_mpv, "cache-speed", MPV_FORMAT_INT64, &bytesPerSecond);
    const auto staleRate = m_networkPlayback && m_buffering && m_bufferingWithoutInput.isValid()
        && m_bufferingWithoutInput.elapsed() >= staleBufferingRateMs;
    if (staleRate && m_networkSpeedBytesPerSecond > 0) {
        AppLogger::warning(QStringLiteral("player"), QStringLiteral("Playback is buffering without new cached media"));
    }
    const auto measuredNetworkSpeed = staleRate ? 0 : cacheSpeedStatus >= 0 && m_networkPlayback
        ? std::max<int64_t>(0, bytesPerSecond)
        : -1;
    updatePlaybackMetrics(frameRate, measuredNetworkSpeed);

    if (measuredNetworkSpeed > 0) {
        const auto sampledBytes = static_cast<qint64>(std::llround(
            static_cast<double>(measuredNetworkSpeed) * static_cast<double>(elapsedMs) / 1000.0));
        if (sampledBytes > 0) {
            emit playbackNetworkBytes(sampledBytes);
        }
    }
    sampleVideoOutputDrops(elapsedMs);
}

QString PlayerController::videoOutputMemory() const
{
    return m_videoOutputMemory;
}

void PlayerController::setVideoOutputMemory(const QString& memory)
{
    // Read when the handle initializes; later updates only refresh the copy
    // that is reported back after the next successful trial.
    m_videoOutputMemory = memory;
}

QString PlayerController::videoOutputNoticeKind() const
{
    return m_videoOutputNoticeKind;
}

QString PlayerController::videoOutputNoticeBackend() const
{
    return m_videoOutputNoticeBackend;
}

void PlayerController::dismissVideoOutputNotice()
{
    setVideoOutputNotice({}, {});
}

void PlayerController::setVideoOutputNotice(QString kind, QString backend)
{
    if (m_videoOutputNoticeKind == kind && m_videoOutputNoticeBackend == backend) return;
    m_videoOutputNoticeKind = std::move(kind);
    m_videoOutputNoticeBackend = std::move(backend);
    emit videoOutputNoticeChanged();
}

bool PlayerController::switchVideoOutputForCurrentFile(const QString& api)
{
    const auto priorities = gpuApiPriorityList(api);
    if (!m_mpv || priorities.isEmpty()) return false;
    // File-local: mpv reinitializes video output, keeps the position and
    // restores the global value when this file ends or is replaced.
    const auto status = mpv_set_property_string(m_mpv, "file-local-options/gpu-api", priorities.constData());
    if (status < 0) {
        AppLogger::warning(QStringLiteral("player"),
                           QStringLiteral("Unable to switch this video to %1: %2")
                               .arg(videoOutputDisplayName(api), QString::fromUtf8(mpv_error_string(status))));
        return false;
    }
    return true;
}

void PlayerController::learnVideoOutput(const QString& api)
{
    const auto memory = encodeVideoOutputMemory(m_hardwareSignature, api);
    if (memory.isEmpty()) return;
    m_learnedVideoOutputApi = api;
    if (memory == m_videoOutputMemory) return;
    m_videoOutputMemory = memory;
    AppLogger::info(QStringLiteral("player"),
                    QStringLiteral("Automatic video output learned %1 for this machine").arg(videoOutputDisplayName(api)));
    emit videoOutputLearned(memory);
}

void PlayerController::sampleVideoOutputDrops(qint64 elapsedMs)
{
#ifdef Q_OS_WIN
    if (!m_mpv || m_headless || !m_windowId || !m_automaticVideoOutput || m_videoOutputSelector.settled()) {
        return;
    }
    if (m_pictureInPictureActive) {
        m_videoOutputSelector.interrupt();
        return;
    }
    if (m_trialSwitchPending && m_trialSwitchElapsed.isValid() && m_trialSwitchElapsed.elapsed() >= 5000) {
        // Normally completed by MPV_EVENT_PLAYBACK_RESTART after the in-place
        // reinitialization; do not let a missing event stall the trial.
        finishVideoOutputSwitch();
        m_videoOutputSelector.interrupt();
        return;
    }
    if (m_paused || m_loading || m_buffering || m_seeking || m_trialSwitchPending || m_position <= 0.0) {
        m_videoOutputSelector.interrupt();
        return;
    }

    int64_t droppedFrames = -1;
    if (mpv_get_property(m_mpv, "frame-drop-count", MPV_FORMAT_INT64, &droppedFrames) < 0) {
        m_videoOutputSelector.interrupt();
        return;
    }

    switch (m_videoOutputSelector.sample(droppedFrames, elapsedMs)) {
    case AutomaticVideoOutputSelector::Decision::None:
        return;
    case AutomaticVideoOutputSelector::Decision::TryAlternative: {
        const auto currentApi = videoOutputApiForContext(currentGpuContext(m_mpv));
        const auto alternative = currentApi == QStringLiteral("d3d11") ? QStringLiteral("vulkan")
            : currentApi == QStringLiteral("vulkan")                   ? QStringLiteral("d3d11")
                                                                       : QString();
        int seekable = 0;
        const auto canSwitch = !alternative.isEmpty()
            && mpv_get_property(m_mpv, "seekable", MPV_FORMAT_FLAG, &seekable) >= 0 && seekable;
        AppLogger::info(QStringLiteral("player"),
                        QStringLiteral("Sustained frame drops on %1 (%2/s)")
                            .arg(currentApi.isEmpty() ? QStringLiteral("unknown API") : videoOutputDisplayName(currentApi))
                            .arg(m_videoOutputSelector.baselineDropsPerSecond(), 0, 'f', 1));
        if (!canSwitch || !switchVideoOutputForCurrentFile(alternative)) {
            m_videoOutputSelector.settle();
            return;
        }
        m_trialOriginalApi = currentApi;
        m_trialTargetApi = alternative;
        m_trialSwitchPending = true;
        m_trialSwitchElapsed.start();
        AppLogger::info(QStringLiteral("player"),
                        QStringLiteral("Automatic video output is trying %1 for this video")
                            .arg(videoOutputDisplayName(alternative)));
        setVideoOutputNotice(QStringLiteral("switched"), videoOutputDisplayName(alternative));
        return;
    }
    case AutomaticVideoOutputSelector::Decision::KeepAlternative:
        AppLogger::info(QStringLiteral("player"),
                        QStringLiteral("%1 reduced frame drops from %2/s to %3/s")
                            .arg(videoOutputDisplayName(m_trialTargetApi))
                            .arg(m_videoOutputSelector.baselineDropsPerSecond(), 0, 'f', 1)
                            .arg(m_videoOutputSelector.trialDropsPerSecond(), 0, 'f', 1));
        learnVideoOutput(m_trialTargetApi);
        return;
    case AutomaticVideoOutputSelector::Decision::ReturnToOriginal:
        AppLogger::info(QStringLiteral("player"),
                        QStringLiteral("%1 did not reduce frame drops (%2/s before, %3/s during trial)")
                            .arg(videoOutputDisplayName(m_trialTargetApi))
                            .arg(m_videoOutputSelector.baselineDropsPerSecond(), 0, 'f', 1)
                            .arg(m_videoOutputSelector.trialDropsPerSecond(), 0, 'f', 1));
        if (switchVideoOutputForCurrentFile(m_trialOriginalApi)) {
            setVideoOutputNotice(QStringLiteral("restored"), videoOutputDisplayName(m_trialOriginalApi));
        }
        learnVideoOutput(m_trialOriginalApi);
        return;
    }
#else
    Q_UNUSED(elapsedMs)
#endif
}

void PlayerController::finishVideoOutputSwitch()
{
    m_trialSwitchPending = false;
    const auto activeApi = videoOutputApiForContext(currentGpuContext(m_mpv));
    AppLogger::info(QStringLiteral("player"),
                    QStringLiteral("Automatic video output trial of %1; active API: %2")
                        .arg(videoOutputDisplayName(m_trialTargetApi),
                             activeApi.isEmpty() ? QStringLiteral("unknown") : activeApi));
    if (activeApi != m_trialTargetApi) {
        // mpv fell back along the priority list (for example no Vulkan
        // driver), so the previous API stays in use for this machine.
        m_videoOutputSelector.settle();
        learnVideoOutput(m_trialOriginalApi);
        setVideoOutputNotice({}, {});
    }
}

void PlayerController::resetVideoOutputSelection()
{
    m_videoOutputSelector.reset();
    m_trialOriginalApi.clear();
    m_trialTargetApi.clear();
    m_trialSwitchPending = false;
    m_trialSwitchElapsed.invalidate();
    setVideoOutputNotice({}, {});
}

void PlayerController::handlePropertyChange(const char* name, int format, void* data)
{
    if (!name) {
        return;
    }

    const auto propertyName = QString::fromLatin1(name);
    if (propertyName == QStringLiteral("demuxer-cache-duration") && format == MPV_FORMAT_NONE) {
        updateCacheDuration(-1.0);
        return;
    }
    if (propertyName == QStringLiteral("metadata") && format == MPV_FORMAT_NONE) {
        setAudioMetadata({}, {}, {}, {}, {}, {});
        return;
    }
    if (!data || format == MPV_FORMAT_NONE) {
        return;
    }

    if (propertyName == QStringLiteral("time-pos") && format == MPV_FORMAT_DOUBLE) {
        const auto value = *static_cast<double*>(data);
        if (std::isfinite(value)) {
            m_position = value;
            emit playbackStateChanged();
        }
    } else if (propertyName == QStringLiteral("duration") && format == MPV_FORMAT_DOUBLE) {
        const auto value = *static_cast<double*>(data);
        if (std::isfinite(value) && value >= 0.0) {
            m_duration = value;
            emit playbackStateChanged();
        }
    } else if (propertyName == QStringLiteral("pause") && format == MPV_FORMAT_FLAG) {
        m_paused = *static_cast<int*>(data) != 0;
        if (m_paused) m_videoOutputSelector.interrupt();
        emit playbackStateChanged();
    } else if (propertyName == QStringLiteral("volume") && format == MPV_FORMAT_DOUBLE) {
        const auto value = *static_cast<double*>(data);
        if (std::isfinite(value)) {
            const int volume = static_cast<int>(std::clamp(value, 0.0, 100.0));
            if (std::exchange(m_volume, volume) != volume) emit volumeChanged();
        }
    } else if (propertyName == QStringLiteral("speed") && format == MPV_FORMAT_DOUBLE) {
        const auto value = *static_cast<double*>(data);
        if (std::isfinite(value)) {
            m_speed = value;
            emit speedChanged();
        }
    } else if (propertyName == QStringLiteral("track-list") && format == MPV_FORMAT_NODE) {
        updateTracks();
    } else if (propertyName == QStringLiteral("metadata") && format == MPV_FORMAT_NODE) {
        updateAudioMetadata(*static_cast<mpv_node*>(data));
    } else if (propertyName == QStringLiteral("paused-for-cache") && format == MPV_FORMAT_FLAG) {
        const auto buffering = *static_cast<int*>(data) != 0;
        if (buffering && !m_buffering) {
            m_bufferingWithoutInput.start();
            m_videoOutputSelector.interrupt();
        }
        m_buffering = buffering;
        if (!m_buffering) {
            m_bufferingWithoutInput.invalidate();
            m_bufferingProgress = 0;
        }
        emit playbackStateChanged();
    } else if (propertyName == QStringLiteral("demuxer-cache-time") && format == MPV_FORMAT_DOUBLE) {
        if (m_buffering && std::isfinite(*static_cast<double*>(data))) {
            m_bufferingWithoutInput.restart();
        }
    } else if (propertyName == QStringLiteral("cache-buffering-state") && format == MPV_FORMAT_INT64) {
        m_bufferingProgress = std::clamp(static_cast<int>(*static_cast<int64_t*>(data)), 0, 100);
        emit playbackStateChanged();
    } else if (propertyName == QStringLiteral("seeking") && format == MPV_FORMAT_FLAG) {
        m_seeking = *static_cast<int*>(data) != 0;
        if (m_seeking) m_videoOutputSelector.interrupt();
        emit playbackStateChanged();
    } else if (propertyName == QStringLiteral("idle-active") && format == MPV_FORMAT_FLAG) {
        const auto idle = *static_cast<int*>(data) != 0;
        if (idle && (m_loading || m_buffering || m_seeking)) {
            m_loading = false;
            m_buffering = false;
            m_seeking = false;
            m_bufferingProgress = 0;
            updateCacheDuration(-1.0);
            emit playbackStateChanged();
        }
    } else if (propertyName == QStringLiteral("demuxer-cache-duration") && format == MPV_FORMAT_DOUBLE) {
        updateCacheDuration(*static_cast<double*>(data));
    }
}

void PlayerController::updateTracks()
{
    if (!m_mpv || m_waitingForVideoOutput) {
        return;
    }

    mpv_node root {};
    const auto status = mpv_get_property(m_mpv, "track-list", MPV_FORMAT_NODE, &root);
    if (status < 0) {
        return;
    }

    std::vector<TrackInfo> subtitles;
    std::vector<TrackInfo> audioTracks;
    VideoTrackDetails videoTrack;

    if (root.format == MPV_FORMAT_NODE_ARRAY && root.u.list) {
        for (int i = 0; i < root.u.list->num; ++i) {
            const auto& entry = root.u.list->values[i];
            if (entry.format != MPV_FORMAT_NODE_MAP || !entry.u.list) {
                continue;
            }

            TrackInfo track;
            int videoWidth = -1;
            int videoHeight = -1;
            double videoFrameRate = 0.0;
            qint64 videoBitrate = 0;
            bool albumArt = false;
            for (int j = 0; j < entry.u.list->num; ++j) {
                const auto key = QString::fromUtf8(entry.u.list->keys[j]);
                const auto& value = entry.u.list->values[j];
                if (key == QStringLiteral("id")) {
                    track.id = nodeInt(value);
                } else if (key == QStringLiteral("ff-index")) {
                    track.ffmpegIndex = nodeInt(value);
                } else if (key == QStringLiteral("type")) {
                    track.type = nodeString(value);
                } else if (key == QStringLiteral("title")) {
                    track.title = nodeString(value);
                } else if (key == QStringLiteral("lang")) {
                    track.language = nodeString(value);
                } else if (key == QStringLiteral("codec")) {
                    track.codec = nodeString(value);
                } else if (key == QStringLiteral("selected")) {
                    track.selected = nodeBool(value);
                } else if (key == QStringLiteral("demux-w")) {
                    videoWidth = nodeInt(value);
                } else if (key == QStringLiteral("demux-h")) {
                    videoHeight = nodeInt(value);
                } else if (key == QStringLiteral("demux-fps")) {
                    videoFrameRate = nodeDouble(value);
                } else if (key == QStringLiteral("demux-bitrate")) {
                    videoBitrate = nodeInt64(value);
                } else if (key == QStringLiteral("hls-bitrate") && videoBitrate <= 0) {
                    videoBitrate = nodeInt64(value);
                } else if (key == QStringLiteral("albumart")) {
                    albumArt = nodeBool(value);
                }
            }

            if (track.type == QStringLiteral("sub")) {
                subtitles.push_back(track);
            } else if (track.type == QStringLiteral("audio")) {
                audioTracks.push_back(track);
            } else if (track.type == QStringLiteral("video")) {
                const VideoTrackDetails candidate {
                    true,
                    track.selected,
                    albumArt,
                    track.codec,
                    videoWidth,
                    videoHeight,
                    videoFrameRate,
                    videoBitrate,
                };
                if (!videoTrack.available || candidate.selected) {
                    videoTrack = candidate;
                }
            }
        }
    }

    mpv_free_node_contents(&root);

    if (m_preferredSubtitleFileLoaded && !m_preferredSubtitleSelectionApplied) {
        const auto preferred = std::ranges::find(
            subtitles,
            m_preferredSubtitleStreamIndex,
            &TrackInfo::ffmpegIndex);
        if (preferred != subtitles.end()) {
            int64_t subtitleId = preferred->id;
            const auto selectResult = mpv_set_property(m_mpv, "sid", MPV_FORMAT_INT64, &subtitleId);
            if (selectResult >= 0) {
                m_preferredSubtitleSelectionApplied = true;
                for (auto& subtitle : subtitles) {
                    subtitle.selected = subtitle.id == preferred->id;
                }
                AppLogger::info(QStringLiteral("player"),
                                QStringLiteral("Selected preferred embedded subtitle stream index %1")
                                    .arg(m_preferredSubtitleStreamIndex));
            } else {
                AppLogger::warning(QStringLiteral("player"),
                                   QStringLiteral("Unable to select preferred embedded subtitle: %1")
                                       .arg(QString::fromUtf8(mpv_error_string(selectResult))));
            }
        }
    }
    m_subtitleTracks.setTracks(std::move(subtitles));
    m_audioTracks.setTracks(std::move(audioTracks));
    updateAudioCoverTrack(videoTrack.available && videoTrack.albumArt);
    if (videoTrack.available) {
        updateVideoInfo(formatVideoResolution(videoTrack.width, videoTrack.height),
                        formatVideoCodec(videoTrack.codec),
                        formatFrameRate(videoTrack.frameRate),
                        formatBitrate(videoTrack.bitrate));
    } else {
        updateVideoInfo({}, {}, {}, {});
    }
    emit tracksChanged();
}

void PlayerController::updateAudioMetadata()
{
    if (!m_mpv) {
        setAudioMetadata({}, {}, {}, {}, {}, {});
        return;
    }

    mpv_node root {};
    const auto status = mpv_get_property(m_mpv, "metadata", MPV_FORMAT_NODE, &root);
    if (status < 0) {
        setAudioMetadata({}, {}, {}, {}, {}, {});
        return;
    }

    updateAudioMetadata(root);
    mpv_free_node_contents(&root);
}

void PlayerController::updateAudioMetadata(const mpv_node& root)
{
    QHash<QString, QString> metadata;
    if (root.format == MPV_FORMAT_NODE_MAP && root.u.list) {
        for (int i = 0; i < root.u.list->num; ++i) {
            const auto* rawKey = root.u.list->keys[i];
            if (!rawKey) {
                continue;
            }
            const auto value = nodeString(root.u.list->values[i]).trimmed();
            if (!value.isEmpty()) {
                metadata.insert(QString::fromUtf8(rawKey).trimmed().toLower(), value);
            }
        }
    }

    const auto firstValue = [&metadata](std::initializer_list<QString> keys) {
        for (const auto& key : keys) {
            const auto value = metadata.value(key);
            if (!value.isEmpty()) {
                return value;
            }
        }
        return QString {};
    };

    setAudioMetadata(firstValue({ QStringLiteral("title") }),
                     firstValue({ QStringLiteral("artist"),
                                  QStringLiteral("album_artist"),
                                  QStringLiteral("albumartist"),
                                  QStringLiteral("album artist"),
                                  QStringLiteral("performer") }),
                     firstValue({ QStringLiteral("album") }),
                     firstValue({ QStringLiteral("genre") }),
                     firstValue({ QStringLiteral("date"), QStringLiteral("year") }),
                     firstValue({ QStringLiteral("track"), QStringLiteral("tracknumber") }));
}

void PlayerController::setAudioMetadata(QString title,
                                        QString artist,
                                        QString album,
                                        QString genre,
                                        QString date,
                                        QString track)
{
    if (m_audioTitle == title && m_audioArtist == artist && m_audioAlbum == album &&
        m_audioGenre == genre && m_audioDate == date && m_audioTrack == track) {
        return;
    }

    m_audioTitle = std::move(title);
    m_audioArtist = std::move(artist);
    m_audioAlbum = std::move(album);
    m_audioGenre = std::move(genre);
    m_audioDate = std::move(date);
    m_audioTrack = std::move(track);
    emit audioMetadataChanged();
}

void PlayerController::updateAudioCoverTrack(bool available)
{
    if (!m_headlessAudioOutput) {
        return;
    }
    if (!available) {
        if (m_audioCoverTrackAvailable || !m_audioCoverUrl.isEmpty()) {
            resetAudioCover();
        }
        return;
    }

    m_audioCoverTrackAvailable = true;
    if (m_audioCoverUrl.isEmpty() && !m_audioCoverCapturePending && !m_audioCoverCaptureExhausted) {
        m_audioCoverCapturePending = true;
        m_audioCoverCaptureAttempts = 0;
    }
    // Every capture entry point is event driven (video-reconfig / playback-restart),
    // and those events can all fire before the album-art track gets flagged in the
    // track list — most visibly on WebDAV streams. A later track-list update that
    // arms the capture would then wait for an event that never comes again, so kick
    // one attempt directly as well.
    if (m_audioCoverCapturePending && m_audioCoverCaptureAttempts == 0) {
        scheduleAudioCoverCapture(120);
    }
}

void PlayerController::captureAudioCover()
{
    if (!m_mpv || !m_headlessAudioOutput || !m_audioCoverTrackAvailable ||
        !m_audioCoverCapturePending || m_audioCoverCaptureExhausted || m_audioCoverRequest != 0) {
        return;
    }

    ++m_audioCoverCaptureAttempts;
    // mpv 0.37 accepts only the capture mode and returns BGR0.
    const char* args[] = { "screenshot-raw", "video", nullptr };
    m_audioCoverRequest = ++m_audioCoverRequestCounter;
    const auto status = mpv_command_async(m_mpv, m_audioCoverRequest, args);
    if (status < 0) {
        m_audioCoverRequest = 0;
        handleAudioCoverCaptureFailure(QString::fromUtf8(mpv_error_string(status)));
    }
}

void PlayerController::receiveAudioCover(const mpv_node& result)
{
    int width = -1;
    int height = -1;
    qint64 stride = 0;
    QString format;
    const mpv_byte_array* bytes = nullptr;
    if (result.format == MPV_FORMAT_NODE_MAP && result.u.list) {
        for (int i = 0; i < result.u.list->num; ++i) {
            const auto key = QString::fromUtf8(result.u.list->keys[i]);
            const auto& value = result.u.list->values[i];
            if (key == QStringLiteral("w")) {
                width = nodeInt(value);
            } else if (key == QStringLiteral("h")) {
                height = nodeInt(value);
            } else if (key == QStringLiteral("stride")) {
                stride = nodeInt64(value);
            } else if (key == QStringLiteral("format")) {
                format = nodeString(value);
            } else if (key == QStringLiteral("data") && value.format == MPV_FORMAT_BYTE_ARRAY) {
                bytes = value.u.ba;
            }
        }
    }

    constexpr auto maxCoverDimension = 8192;
    constexpr qint64 maxCoverBytes = 128LL * 1024LL * 1024LL;
    const auto rowBytes = static_cast<qint64>(width) * 4;
    if (stride < -maxCoverBytes || stride > maxCoverBytes) {
        handleAudioCoverCaptureFailure(QStringLiteral("invalid screenshot stride"));
        return;
    }
    const auto absoluteStride = std::abs(stride);
    const auto requiredBytes = height > 0 ? absoluteStride * (height - 1LL) + rowBytes : 0;
    if (width <= 0 || height <= 0 || width > maxCoverDimension || height > maxCoverDimension ||
        format != QStringLiteral("bgr0") || !bytes || !bytes->data || stride == 0 ||
        absoluteStride < rowBytes || requiredBytes <= 0 || requiredBytes > maxCoverBytes ||
        static_cast<quint64>(requiredBytes) > static_cast<quint64>(bytes->size)) {
        handleAudioCoverCaptureFailure(QStringLiteral("invalid screenshot data"));
        return;
    }

    QImage cover(width, height, QImage::Format_RGB32);
    if (cover.isNull()) {
        handleAudioCoverCaptureFailure(QStringLiteral("unable to allocate cover image"));
        return;
    }

    const auto* source = static_cast<const uchar*>(bytes->data);
    for (int y = 0; y < height; ++y) {
        const auto* sourceRow = source + static_cast<qint64>(y) * stride;
        auto* pixels = reinterpret_cast<QRgb*>(cover.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const auto* bgr = sourceRow + x * 4;
            pixels[x] = qRgb(bgr[2], bgr[1], bgr[0]);
        }
    }

    constexpr auto maxStoredCoverSize = 1024;
    if (cover.width() > maxStoredCoverSize || cover.height() > maxStoredCoverSize) {
        cover = cover.scaled(maxStoredCoverSize,
                             maxStoredCoverSize,
                             Qt::KeepAspectRatio,
                             Qt::SmoothTransformation);
    }
    if (!m_audioCoverDirectory.isValid()) {
        handleAudioCoverCaptureFailure(QStringLiteral("temporary cover directory is unavailable"));
        return;
    }

    const auto outputPath = m_audioCoverDirectory.filePath(
        QStringLiteral("cover-%1.bmp").arg(++m_audioCoverFileCounter));
    if (!cover.save(outputPath, "BMP")) {
        handleAudioCoverCaptureFailure(QStringLiteral("unable to save cover image"));
        return;
    }

    const auto previousPath = std::exchange(m_audioCoverPath, outputPath);
    m_audioCoverUrl = QUrl::fromLocalFile(outputPath);
    m_audioCoverCapturePending = false;
    m_audioCoverCaptureExhausted = false;
    if (!previousPath.isEmpty() && previousPath != outputPath) {
        QFile::remove(previousPath);
    }
    emit audioCoverChanged();
}

void PlayerController::handleAudioCoverCaptureFailure(const QString& reason)
{
    // The embedded art of a streamed file only becomes capturable once the image
    // track actually decodes. Giving up after one short burst lost that race on
    // slow WebDAV responses and left the cover empty for the rest of the track
    // (exhausted blocks both event-driven retries and re-arming), which is why
    // covers loaded only sometimes. Keep retrying at a slower cadence within a
    // bounded total budget instead.
    constexpr auto fastBurstAttempts = 3;
    constexpr auto maxTotalAttempts = 18;
    if (m_audioCoverCaptureAttempts < fastBurstAttempts) {
        scheduleAudioCoverCapture(140);
        return;
    }
    if (m_audioCoverCaptureAttempts < maxTotalAttempts) {
        scheduleAudioCoverCapture(600);
        return;
    }
    m_audioCoverCapturePending = false;
    m_audioCoverCaptureExhausted = true;
    AppLogger::warning(QStringLiteral("player"),
                       QStringLiteral("Unable to capture embedded audio cover: %1").arg(reason));
}

void PlayerController::resetAudioCover()
{
    ++m_audioCoverGeneration;
    if (m_mpv && m_audioCoverRequest != 0) mpv_abort_async_command(m_mpv, m_audioCoverRequest);
    m_audioCoverRequest = 0;
    m_audioCoverTrackAvailable = false;
    m_audioCoverCapturePending = false;
    m_audioCoverCaptureExhausted = false;
    m_audioCoverCaptureAttempts = 0;
    if (!m_audioCoverPath.isEmpty()) {
        QFile::remove(m_audioCoverPath);
        m_audioCoverPath.clear();
    }
    if (!m_audioCoverUrl.isEmpty()) {
        m_audioCoverUrl = QUrl {};
        emit audioCoverChanged();
    }
}

void PlayerController::scheduleAudioCoverCapture(int delayMs)
{
    const auto generation = m_audioCoverGeneration;
    QTimer::singleShot(delayMs, this, [this, generation] {
        if (generation == m_audioCoverGeneration) captureAudioCover();
    });
}

bool PlayerController::setProperty(const char* name, int format, void* value)
{
    const auto status = mpv_set_property(m_mpv, name, static_cast<mpv_format>(format), value);
    if (status >= 0) return true;
    const auto message = QStringLiteral("Unable to set playback property %1: %2")
        .arg(QString::fromLatin1(name), QString::fromUtf8(mpv_error_string(status)));
    AppLogger::warning(QStringLiteral("player"), message);
    emit errorOccurred(message);
    return false;
}

void PlayerController::updateVideoInfo(QString resolution, QString codec, QString frameRate, QString bitrate)
{
    if (m_videoResolution == resolution &&
        m_videoCodec == codec &&
        m_videoFrameRate == frameRate &&
        m_videoBitrate == bitrate) {
        return;
    }

    m_videoResolution = std::move(resolution);
    m_videoCodec = std::move(codec);
    m_videoFrameRate = std::move(frameRate);
    m_videoBitrate = std::move(bitrate);
    emit videoInfoChanged();
}

void PlayerController::updateCacheDuration(double seconds)
{
    const auto normalized = std::isfinite(seconds) && seconds >= 0.0 ? seconds : -1.0;
    if (std::abs(m_cacheDurationSeconds - normalized) < 0.1) {
        return;
    }
    m_cacheDurationSeconds = normalized;
    emit cacheStatsChanged();
}

void PlayerController::updatePlaybackMetrics(double frameRate, qint64 networkSpeedBytesPerSecond)
{
    const auto normalizedFrameRate = std::isfinite(frameRate) && frameRate > 0.0 ? frameRate : -1.0;
    const auto normalizedNetworkSpeed = networkSpeedBytesPerSecond >= 0 ? networkSpeedBytesPerSecond : -1;
    if (std::abs(m_currentFrameRate - normalizedFrameRate) < 0.005 &&
        m_networkSpeedBytesPerSecond == normalizedNetworkSpeed) {
        return;
    }

    m_currentFrameRate = normalizedFrameRate;
    m_networkSpeedBytesPerSecond = normalizedNetworkSpeed;
    emit playbackMetricsChanged();
}

void PlayerController::resetPlaybackState()
{
    m_waitingForVideoOutput = false;
    resetVideoOutputSelection();
    const auto stateChanged = !m_paused || m_loading || m_buffering || m_seeking || m_position != 0.0 || m_duration != 0.0 || m_bufferingProgress != 0;
    m_paused = true;
    m_loading = false;
    m_buffering = false;
    m_bufferingWithoutInput.invalidate();
    m_seeking = false;
    m_bufferingProgress = 0;
    m_position = 0.0;
    m_duration = 0.0;
    m_subtitleTracks.setTracks({});
    m_audioTracks.setTracks({});
    updateVideoInfo({}, {}, {}, {});
    setAudioMetadata({}, {}, {}, {}, {}, {});
    resetAudioCover();
    updateCacheDuration(-1.0);
    updatePlaybackMetrics(-1.0, -1);
    m_networkPlayback = false;
    emit tracksChanged();
    if (stateChanged) {
        emit playbackStateChanged();
    }
}

QString PlayerController::nodeString(const mpv_node& node)
{
    if (node.format == MPV_FORMAT_STRING && node.u.string) {
        return QString::fromUtf8(node.u.string);
    }
    return {};
}

int PlayerController::nodeInt(const mpv_node& node, int fallback)
{
    if (node.format == MPV_FORMAT_INT64) {
        return static_cast<int>(node.u.int64);
    }
    return fallback;
}

qint64 PlayerController::nodeInt64(const mpv_node& node, qint64 fallback)
{
    if (node.format == MPV_FORMAT_INT64) {
        return static_cast<qint64>(node.u.int64);
    }
    return fallback;
}

double PlayerController::nodeDouble(const mpv_node& node, double fallback)
{
    if (node.format == MPV_FORMAT_DOUBLE) {
        return node.u.double_;
    }
    if (node.format == MPV_FORMAT_INT64) {
        return static_cast<double>(node.u.int64);
    }
    return fallback;
}

bool PlayerController::nodeBool(const mpv_node& node, bool fallback)
{
    if (node.format == MPV_FORMAT_FLAG) {
        return node.u.flag != 0;
    }
    return fallback;
}

bool PlayerController::command(const char** args)
{
    const auto status = mpv_command(m_mpv, args);
    if (status < 0) {
        emit errorOccurred(QString::fromUtf8(mpv_error_string(status)));
        return false;
    }
    return true;
}
