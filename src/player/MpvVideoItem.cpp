#include "player/MpvVideoItem.h"

#include "utils/AppLogger.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QScopedValueRollback>
#include <QSurfaceFormat>
#include <QTimer>
#include <QtMath>

#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr auto nativeResizeFrameIntervalMs = 16;
constexpr auto nativeResizeSmoothTimeSeconds = 0.075;
constexpr auto nativeResizeMaximumFrameSeconds = 0.05;
constexpr auto nativeResizeSnapDistance = 0.5;
constexpr auto nativeResizeSnapVelocity = 2.0;

qreal smoothDamp(qreal current, qreal target, qreal& velocity, qreal deltaSeconds)
{
    if (qFuzzyCompare(current + 1.0, target + 1.0)) {
        velocity = 0.0;
        return target;
    }

    const auto omega = 2.0 / nativeResizeSmoothTimeSeconds;
    const auto scaledDelta = omega * deltaSeconds;
    const auto decay = 1.0 /
        (1.0 + scaledDelta + 0.48 * scaledDelta * scaledDelta +
         0.235 * scaledDelta * scaledDelta * scaledDelta);
    const auto difference = current - target;
    const auto step = (velocity + omega * difference) * deltaSeconds;
    velocity = (velocity - omega * step) * decay;
    const auto next = target + (difference + step) * decay;
    const auto crossedTarget = (target > current && next > target) ||
        (target < current && next < target);
    if (crossedTarget) {
        velocity = 0.0;
        return target;
    }
    return next;
}

QRect roundedGeometry(const QRectF& geometry)
{
    return {
        qRound(geometry.x()),
        qRound(geometry.y()),
        qMax(1, qRound(geometry.width())),
        qMax(1, qRound(geometry.height())),
    };
}
}

#ifdef Q_OS_WIN
namespace {
constexpr auto mpvHostWindowClassName = L"VibePlayerMpvHostWindow";

LRESULT CALLBACK mpvHostWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    // Let DefWindowProc paint the class's black background. Claiming the erase
    // succeeded without drawing exposes desktop/stale pixels before mpv's first
    // frame. WS_CLIPCHILDREN keeps this fallback off mpv's active video surface.
    if (message == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void registerMpvHostWindowClass()
{
    static const bool registered = [] {
        WNDCLASSEXW windowClass {};
        windowClass.cbSize = sizeof(WNDCLASSEXW);
        windowClass.style = CS_OWNDC;
        windowClass.lpfnWndProc = mpvHostWindowProc;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
        windowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        windowClass.lpszClassName = mpvHostWindowClassName;
        return RegisterClassExW(&windowClass) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }();
    Q_UNUSED(registered);
}

HWND hwndFromId(quintptr id)
{
    return reinterpret_cast<HWND>(id);
}

void enableChildWindowClipping(HWND hwnd)
{
    const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    const auto clippedStyle = style | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    if (clippedStyle != style) {
        SetWindowLongPtrW(hwnd, GWL_STYLE, clippedStyle);
        SetWindowPos(hwnd,
                     nullptr,
                     0,
                     0,
                     0,
                     0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

struct NativeVideoGeometry {
    QPoint topLeft;
    QSize size;
    QPoint logicalTopLeft;
    QSize logicalSize;
    qreal devicePixelRatio { 1.0 };
};

NativeVideoGeometry nativeVideoGeometry(QWindow* window, QQuickItem* item)
{
    const auto dpr = qMax<qreal>(1.0, window ? window->devicePixelRatio() : 1.0);
    const auto sceneTopLeft = item ? item->mapToScene(QPointF(0, 0)) : QPointF();
    const auto size = item ? item->size() : QSizeF(window->size());
    const auto logicalTopLeft = QPoint(qRound(sceneTopLeft.x()), qRound(sceneTopLeft.y()));
    const auto logicalSize = size.toSize().expandedTo(QSize(1, 1));

    return {
        QPoint(qRound(sceneTopLeft.x() * dpr), qRound(sceneTopLeft.y() * dpr)),
        (size * dpr).toSize().expandedTo(QSize(1, 1)),
        logicalTopLeft,
        logicalSize,
        dpr,
    };
}

}
#endif

MpvVideoItem::MpvVideoItem(QQuickItem* parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, false);
    m_geometryAnimationTimer.setInterval(nativeResizeFrameIntervalMs);
    m_geometryAnimationTimer.setSingleShot(false);
    m_geometryAnimationTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_geometryAnimationTimer,
            &QTimer::timeout,
            this,
            &MpvVideoItem::advanceWindowGeometryAnimation);
    connect(&m_controller, &PlayerController::errorOccurred, this, &MpvVideoItem::errorOccurred);
    connect(&m_controller, &PlayerController::playbackStateChanged, this, &MpvVideoItem::playbackStateChanged);
    connect(&m_controller, &PlayerController::volumeChanged, this, &MpvVideoItem::volumeChanged);
    connect(&m_controller, &PlayerController::speedChanged, this, &MpvVideoItem::speedChanged);
    connect(&m_controller, &PlayerController::playbackOptionsChanged, this, &MpvVideoItem::playbackOptionsChanged);
    connect(&m_controller, &PlayerController::videoInfoChanged, this, &MpvVideoItem::videoInfoChanged);
    connect(&m_controller, &PlayerController::audioMetadataChanged, this, &MpvVideoItem::audioMetadataChanged);
    connect(&m_controller, &PlayerController::audioCoverChanged, this, &MpvVideoItem::audioCoverChanged);
    connect(&m_controller, &PlayerController::cacheStatsChanged, this, &MpvVideoItem::cacheStatsChanged);
    connect(&m_controller, &PlayerController::playbackMetricsChanged, this, &MpvVideoItem::playbackMetricsChanged);
    connect(&m_controller, &PlayerController::videoOutputNoticeChanged, this, &MpvVideoItem::videoOutputNoticeChanged);
    connect(&m_controller, &PlayerController::videoOutputLearned, this, [this](const QString& memory) {
        emit videoOutputMemoryChanged();
        emit videoOutputLearned(memory);
    });
    connect(&m_controller, &PlayerController::tracksChanged, this, &MpvVideoItem::tracksChanged);
    connect(&m_controller, &PlayerController::videoOutputChanged, this, &MpvVideoItem::refreshNativeWindow);
    connect(&m_controller, &PlayerController::playbackRestarted, this, &MpvVideoItem::playbackRestarted);
    connect(&m_controller,
            &PlayerController::playbackEnded,
            this,
            &MpvVideoItem::playbackEnded,
            Qt::QueuedConnection);
    connect(&m_controller, &PlayerController::playbackNetworkBytes, this, &MpvVideoItem::playbackNetworkBytes);
    connect(&m_controller, &PlayerController::renderFrameRequested, this, [this] {
        if (!m_quitting && !m_destroyingNativeWindow) m_controller.renderOpenGlFrame();
    });
#ifdef Q_OS_MACOS
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        m_quitting = true;
        stop();
    });
#endif
}

MpvVideoItem::~MpvVideoItem()
{
    stop();
    destroyNativeWindow();
}

QUrl MpvVideoItem::source() const
{
    return m_source;
}

void MpvVideoItem::setSource(const QUrl& value)
{
    if (m_source == value) {
        return;
    }
    m_source = value;
    emit sourceChanged();
    if (m_source.isEmpty()) {
        stop();
        return;
    }
    m_pendingPlay = true;
    play();
}

double MpvVideoItem::startPosition() const
{
    return m_startPosition;
}

void MpvVideoItem::setStartPosition(double value)
{
    const auto normalized = qMax(0.0, value);
    if (qFuzzyCompare(m_startPosition + 1.0, normalized + 1.0)) {
        return;
    }
    m_startPosition = normalized;
    emit startPositionChanged();
}

int MpvVideoItem::preferredSubtitleStreamIndex() const
{
    return m_preferredSubtitleStreamIndex;
}

void MpvVideoItem::setPreferredSubtitleStreamIndex(int value)
{
    const auto normalized = qMax(-1, value);
    if (m_preferredSubtitleStreamIndex == normalized) {
        return;
    }
    m_preferredSubtitleStreamIndex = normalized;
    emit preferredSubtitleStreamIndexChanged();
}

QString MpvVideoItem::httpUsername() const
{
    return m_httpUsername;
}

void MpvVideoItem::setHttpUsername(const QString& value)
{
    if (m_httpUsername == value) {
        return;
    }
    m_httpUsername = value;
    emit httpAuthChanged();
}

QString MpvVideoItem::httpPassword() const
{
    return m_httpPassword;
}

void MpvVideoItem::setHttpPassword(const QString& value)
{
    if (m_httpPassword == value) {
        return;
    }
    m_httpPassword = value;
    emit httpAuthChanged();
}

bool MpvVideoItem::allowInsecureTls() const
{
    return m_allowInsecureTls;
}

void MpvVideoItem::setAllowInsecureTls(bool value)
{
    if (m_allowInsecureTls == value) {
        return;
    }
    m_allowInsecureTls = value;
    emit httpAuthChanged();
}

bool MpvVideoItem::audioOnly() const
{
    return m_audioOnly;
}

bool MpvVideoItem::localEncryptedPlayback() const
{
    return m_localEncryptedPlayback;
}

void MpvVideoItem::setLocalEncryptedPlayback(bool value)
{
    if (m_localEncryptedPlayback == value) return;
    m_localEncryptedPlayback = value;
    emit localEncryptedPlaybackChanged();
}

bool MpvVideoItem::liveStream() const
{
    return m_liveStream;
}

void MpvVideoItem::setLiveStream(bool value)
{
    if (m_liveStream == value) return;
    m_liveStream = value;
    m_controller.setLiveStream(value);
    emit liveStreamChanged();
}

QString MpvVideoItem::videoOutputMemory() const
{
    return m_controller.videoOutputMemory();
}

void MpvVideoItem::setVideoOutputMemory(const QString& memory)
{
    if (m_controller.videoOutputMemory() == memory) {
        return;
    }
    m_controller.setVideoOutputMemory(memory);
    emit videoOutputMemoryChanged();
}

QString MpvVideoItem::videoOutputNoticeKind() const
{
    return m_controller.videoOutputNoticeKind();
}

QString MpvVideoItem::videoOutputNoticeBackend() const
{
    return m_controller.videoOutputNoticeBackend();
}

void MpvVideoItem::dismissVideoOutputNotice()
{
    m_controller.dismissVideoOutputNotice();
}

bool MpvVideoItem::preferVulkanVideoOutput() const
{
    return m_preferVulkanVideoOutput;
}

void MpvVideoItem::setPreferVulkanVideoOutput(bool enabled)
{
    if (m_preferVulkanVideoOutput == enabled) {
        return;
    }
    m_preferVulkanVideoOutput = enabled;
    emit preferVulkanVideoOutputChanged();
}

void MpvVideoItem::setAudioOnly(bool value)
{
    if (m_audioOnly == value) {
        return;
    }
    m_audioOnly = value;
    emit audioOnlyChanged();
    if (m_source.isEmpty()) {
        return;
    }
    stop();
    m_pendingPlay = true;
    QTimer::singleShot(0, this, [this]() {
        if (m_pendingPlay && !m_source.isEmpty()) {
            play();
        }
    });
}

bool MpvVideoItem::paused() const
{
    return m_controller.paused();
}

bool MpvVideoItem::loading() const
{
    return m_controller.loading();
}

bool MpvVideoItem::buffering() const
{
    return m_controller.buffering();
}

int MpvVideoItem::bufferingProgress() const
{
    return m_controller.bufferingProgress();
}

bool MpvVideoItem::seeking() const
{
    return m_controller.seeking();
}

double MpvVideoItem::position() const
{
    return m_controller.position();
}

double MpvVideoItem::duration() const
{
    return m_controller.duration();
}

int MpvVideoItem::volume() const
{
    return m_controller.volume();
}

double MpvVideoItem::speed() const
{
    return m_controller.speed();
}

bool MpvVideoItem::hardwareDecoding() const
{
    return m_controller.hardwareDecoding();
}

void MpvVideoItem::setHardwareDecoding(bool enabled)
{
    m_controller.setHardwareDecoding(enabled);
}

bool MpvVideoItem::smoothInterpolation() const
{
    return m_controller.smoothInterpolation();
}

void MpvVideoItem::setSmoothInterpolation(bool enabled)
{
    m_controller.setSmoothInterpolation(enabled);
}

QString MpvVideoItem::videoAspectMode() const
{
    return m_controller.videoAspectMode();
}

void MpvVideoItem::setVideoAspectMode(const QString& mode)
{
    m_controller.setVideoAspectMode(mode);
}

bool MpvVideoItem::loopFile() const
{
    return m_controller.loopFile();
}

void MpvVideoItem::setLoopFile(bool enabled)
{
    m_controller.setLoopFile(enabled);
}

double MpvVideoItem::subtitleScale() const
{
    return m_controller.subtitleScale();
}

void MpvVideoItem::setSubtitleScale(double scale)
{
    m_controller.setSubtitleScale(scale);
}

double MpvVideoItem::subtitleDelay() const
{
    return m_controller.subtitleDelay();
}

void MpvVideoItem::setSubtitleDelay(double seconds)
{
    m_controller.setSubtitleDelay(seconds);
}

double MpvVideoItem::audioDelay() const
{
    return m_controller.audioDelay();
}

void MpvVideoItem::setAudioDelay(double seconds)
{
    m_controller.setAudioDelay(seconds);
}

QString MpvVideoItem::videoResolution() const
{
    return m_controller.videoResolution();
}

QString MpvVideoItem::videoCodec() const
{
    return m_controller.videoCodec();
}

QString MpvVideoItem::videoFrameRate() const
{
    return m_controller.videoFrameRate();
}

QString MpvVideoItem::videoBitrate() const
{
    return m_controller.videoBitrate();
}

QString MpvVideoItem::audioTitle() const
{
    return m_controller.audioTitle();
}

QString MpvVideoItem::audioArtist() const
{
    return m_controller.audioArtist();
}

QString MpvVideoItem::audioAlbum() const
{
    return m_controller.audioAlbum();
}

QString MpvVideoItem::audioGenre() const
{
    return m_controller.audioGenre();
}

QString MpvVideoItem::audioDate() const
{
    return m_controller.audioDate();
}

QString MpvVideoItem::audioTrack() const
{
    return m_controller.audioTrack();
}

QUrl MpvVideoItem::audioCoverUrl() const
{
    return m_controller.audioCoverUrl();
}

double MpvVideoItem::cacheDurationSeconds() const
{
    return m_controller.cacheDurationSeconds();
}

double MpvVideoItem::currentFrameRate() const
{
    return m_controller.currentFrameRate();
}

qint64 MpvVideoItem::networkSpeedBytesPerSecond() const
{
    return m_controller.networkSpeedBytesPerSecond();
}

TrackListModel* MpvVideoItem::subtitleTracks()
{
    return m_controller.subtitleTracks();
}

TrackListModel* MpvVideoItem::audioTracks()
{
    return m_controller.audioTracks();
}

void MpvVideoItem::play()
{
    if (m_quitting || m_source.isEmpty()) {
        return;
    }
    if (!m_audioOnly && (!window() || !isVisible() || width() <= 0 || height() <= 0)) {
        m_pendingPlay = true;
        AppLogger::info(QStringLiteral("player"), QStringLiteral("Deferring playback until native video item is visible"));
        return;
    }
    if (m_audioOnly) {
        if (!m_initialized) {
            m_pendingPlay = true;
            m_initialized = m_controller.initializeHeadless(true);
            if (!m_initialized) {
                return;
            }
        }
    } else {
        ensureNativeWindow();
    }
    if (!m_initialized) {
        m_pendingPlay = true;
        AppLogger::warning(QStringLiteral("player"), QStringLiteral("Deferring playback because native mpv window is not initialized"));
        return;
    }
    m_controller.playUrl(sourceString(),
                         m_startPosition,
                         m_httpUsername,
                         m_httpPassword,
                         m_allowInsecureTls,
                         m_preferredSubtitleStreamIndex,
                         m_localEncryptedPlayback);
    m_startPosition = 0.0;
    emit startPositionChanged();
    m_pendingPlay = false;
    if (!m_audioOnly) {
        scheduleNativeWindowRefresh();
    }
}

void MpvVideoItem::pause()
{
    m_controller.pause();
}

void MpvVideoItem::resume()
{
    m_controller.resume();
}

void MpvVideoItem::togglePause()
{
    m_controller.togglePause();
}

void MpvVideoItem::stop()
{
    if (m_destroyingNativeWindow || (m_quitting && !m_initialized && !m_nativeWindowId && !m_pendingPlay)) return;
    emit playbackStopped();
    m_pendingPlay = false;
    disconnectPictureInPictureWindow();
    m_pictureInPictureWindow.clear();
    hideNativeWindow();
    m_controller.stop();
    destroyNativeWindow();
}

void MpvVideoItem::seekRelative(double seconds)
{
    m_controller.seekRelative(seconds);
}

void MpvVideoItem::seekAbsolute(double seconds)
{
    m_controller.seekAbsolute(seconds);
}

void MpvVideoItem::setVolume(int volume)
{
    m_controller.setVolume(volume);
}

void MpvVideoItem::setSpeed(double speed)
{
    m_controller.setSpeed(speed);
}

void MpvVideoItem::loadExternalSubtitle(const QUrl& url)
{
    if (!url.isLocalFile()) {
        emit errorOccurred(QStringLiteral("Only local subtitle files can be loaded"));
        return;
    }
    m_controller.loadExternalSubtitle(url.toLocalFile());
}

void MpvVideoItem::selectSubtitleTrack(int row)
{
    m_controller.selectSubtitleTrack(row);
}

void MpvVideoItem::selectAudioTrack(int row)
{
    m_controller.selectAudioTrack(row);
}

void MpvVideoItem::itemChange(ItemChange change, const ItemChangeData& value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemSceneChange) {
        if ((value.window || m_audioOnly) && !m_source.isEmpty()) {
            if (m_audioOnly) {
                if (m_pendingPlay) {
                    play();
                }
                return;
            }
            ensureNativeWindow();
            if (m_pendingPlay) {
                play();
            }
        } else {
            stop();
            destroyNativeWindow();
        }
    } else if (change == ItemVisibleHasChanged) {
        if (isVisible()) {
            syncWindowGeometry();
            if (!m_source.isEmpty() && m_pendingPlay) {
                play();
            }
        } else if (!m_audioOnly) {
            stop();
        }
    }
}

void MpvVideoItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    syncWindowGeometry();
    if (!m_source.isEmpty() && m_pendingPlay) {
        play();
    }
}

bool MpvVideoItem::eventFilter(QObject* watched, QEvent* event)
{
    // Render API hosts (macOS) must redraw the last frame whenever the
    // surface is exposed or resized, e.g. after moving into the PiP window.
    if (watched == m_nativeWindow && !m_quitting && !m_destroyingNativeWindow) {
        const auto type = event->type();
        if (type == QEvent::Expose || type == QEvent::Resize || type == QEvent::UpdateRequest) {
            m_controller.renderOpenGlFrame();
        }
    }
    return QQuickItem::eventFilter(watched, event);
}

bool MpvVideoItem::pictureInPictureSupported() const
{
    const auto platform = QGuiApplication::platformName();
    return platform == "windows" || platform == "xcb" || platform == "cocoa";
}

void MpvVideoItem::disconnectPictureInPictureWindow()
{
    for (auto& connection : m_pipConnections) {
        if (connection) {
            disconnect(connection);
            connection = {};
        }
    }
    m_pipGeometrySyncQueued = false;
}

void MpvVideoItem::schedulePictureInPictureGeometrySync()
{
    if (m_pipGeometrySyncQueued || m_quitting || m_destroyingNativeWindow || !m_pictureInPictureWindow) {
        return;
    }
    m_pipGeometrySyncQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_pipGeometrySyncQueued = false;
        if (!m_quitting && !m_destroyingNativeWindow && m_pictureInPictureWindow) {
            syncWindowGeometry();
        }
    });
}

bool MpvVideoItem::setPictureInPictureWindow(QWindow* target)
{
    if (target == m_pictureInPictureWindow) return true;
    if (!pictureInPictureSupported() || !window() || !m_initialized || !m_nativeWindowId
        || m_destroyingNativeWindow || m_audioOnly) return false;

    const auto enteringPip = target != nullptr;
#ifdef Q_OS_WIN
    // Tear down Vulkan (winvk) before Win32 SetParent mutates the top-level
    // HWND hierarchy; presenting a live VK_KHR_win32_surface across SetParent
    // and a topmost translucent overlay triggers GPU TDR (0x117) on hybrid
    // Intel/NVIDIA systems.
    if (enteringPip) {
        m_controller.setPictureInPictureActive(true);
    }
#endif
    // Keep this item in the player scene. Detaching it would stop libmpv and
    // invalidate the wid it owns. Move only the native host, before minimizing.
    if (!reparentNativeWindow(target ? target : window())) {
#ifdef Q_OS_WIN
        if (enteringPip) {
            m_controller.setPictureInPictureActive(false);
        }
#endif
        return false;
    }
    disconnectPictureInPictureWindow();
    m_pictureInPictureWindow = target;
    if (target) {
        m_pipConnections[0] = connect(target, &QWindow::widthChanged, this, &MpvVideoItem::schedulePictureInPictureGeometrySync);
        m_pipConnections[1] = connect(target, &QWindow::heightChanged, this, &MpvVideoItem::schedulePictureInPictureGeometrySync);
        m_pipConnections[2] = connect(target, &QWindow::screenChanged, this, &MpvVideoItem::schedulePictureInPictureGeometrySync);
    }
#ifdef Q_OS_WIN
    if (!enteringPip) {
        m_controller.setPictureInPictureActive(false);
    }
#endif
    m_geometryAnimationTimer.stop();
    m_lastNativeGeometry = {};
    syncWindowGeometry();
    return true;
}

bool MpvVideoItem::reparentNativeWindow(QWindow* target)
{
#ifdef Q_OS_WIN
    const auto parentHwnd = hwndFromId(static_cast<quintptr>(target->winId()));
    const auto host = hwndFromId(m_nativeWindowId);
    if (!parentHwnd || !IsWindow(host)) return false;
    if (GetParent(host) == parentHwnd) return true;
    enableChildWindowClipping(parentHwnd);
    // SetParent returns the previous parent, which may itself be null.
    SetLastError(ERROR_SUCCESS);
    if (!SetParent(host, parentHwnd) && GetLastError() != ERROR_SUCCESS) {
        const auto error = GetLastError();
        AppLogger::warning(QStringLiteral("player"), QStringLiteral("Unable to reparent mpv host window: %1").arg(error));
        return false;
    }
    SetWindowPos(host,
                 nullptr,
                 0,
                 0,
                 0,
                 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
#else
    if (!m_nativeWindow) return false;
    if (m_nativeWindow->parent() == target) return true;
    m_nativeWindow->setParent(target);
    if (!m_nativeWindow || m_nativeWindow->parent() != target) return false;
#endif
    m_lastNativeGeometry = {};
    return true;
}

void MpvVideoItem::ensureNativeWindow()
{
    if (m_quitting || m_destroyingNativeWindow) return;
    QWindow* sceneWindow = m_pictureInPictureWindow ? m_pictureInPictureWindow.data() : window();
    if (!sceneWindow || !isVisible() || width() <= 0 || height() <= 0) {
        return;
    }

#ifdef Q_OS_WIN
    const auto parentWindowId = static_cast<quintptr>(sceneWindow->winId());
    auto parentHwnd = hwndFromId(parentWindowId);
    if (!parentHwnd) {
        return;
    }
    enableChildWindowClipping(parentHwnd);

    if (m_nativeWindowId && !IsWindow(hwndFromId(m_nativeWindowId))) destroyNativeWindow();
    if (!m_nativeWindowId) {
        registerMpvHostWindowClass();
        const auto geometry = nativeVideoGeometry(sceneWindow, m_pictureInPictureWindow ? nullptr : this);
        auto hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY,
                                    mpvHostWindowClassName,
                                    L"",
                                    WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                                    geometry.topLeft.x(),
                                    geometry.topLeft.y(),
                                    geometry.size.width(),
                                    geometry.size.height(),
                                    parentHwnd,
                                    nullptr,
                                    GetModuleHandleW(nullptr),
                                    nullptr);
        if (!hwnd) {
            AppLogger::warning(QStringLiteral("player"), QStringLiteral("Unable to create native mpv child HWND"));
            return;
        }
        m_nativeWindowId = reinterpret_cast<quintptr>(hwnd);
        AppLogger::info(QStringLiteral("player"),
                        QStringLiteral("Created native mpv child HWND id=%1 parent=%2 geometry=%3,%4 %5x%6 logical=%7,%8 %9x%10 dpr=%11")
                            .arg(m_nativeWindowId)
                            .arg(parentWindowId)
                            .arg(geometry.topLeft.x())
                            .arg(geometry.topLeft.y())
                            .arg(geometry.size.width())
                            .arg(geometry.size.height())
                            .arg(geometry.logicalTopLeft.x())
                            .arg(geometry.logicalTopLeft.y())
                            .arg(geometry.logicalSize.width())
                            .arg(geometry.logicalSize.height())
                            .arg(geometry.devicePixelRatio, 0, 'f', 2));
    }

#else
    if (!m_nativeWindow) {
        m_nativeWindow = new QWindow(sceneWindow);
        m_nativeWindow->setFlags(Qt::SubWindow | Qt::FramelessWindowHint | Qt::WindowTransparentForInput);
#ifdef Q_OS_MACOS
        // libmpv's Cocoa VOs ignore `wid` and open a standalone mpv window
        // (with mpv's Dock icon). Render through the OpenGL render API into
        // this child surface instead; it still reparents into the PiP window.
        m_nativeWindow->setSurfaceType(QSurface::OpenGLSurface);
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setVersion(3, 2);
        format.setProfile(QSurfaceFormat::CoreProfile);
        m_nativeWindow->setFormat(format);
        m_nativeWindow->installEventFilter(this);
#endif
        m_nativeWindow->create();
        m_nativeWindowId = static_cast<quintptr>(m_nativeWindow->winId());
        connect(m_nativeWindow, &QObject::destroyed, this, [this] {
            m_nativeWindowId = 0;
            if (m_destroyingNativeWindow) return;
            m_initialized = false;
            m_geometryAnimationTimer.stop();
            m_controller.shutdown();
        });
        AppLogger::info(QStringLiteral("player"), QStringLiteral("Created native mpv child window"));
    }

#endif
    if (!reparentNativeWindow(sceneWindow)) {
        emit errorOccurred(QStringLiteral("Unable to move the playback window"));
        return;
    }

    connect(sceneWindow, &QWindow::xChanged, this, &MpvVideoItem::syncWindowGeometry, Qt::UniqueConnection);
    connect(sceneWindow, &QWindow::yChanged, this, &MpvVideoItem::syncWindowGeometry, Qt::UniqueConnection);
    connect(sceneWindow, &QWindow::widthChanged, this, &MpvVideoItem::syncWindowGeometry, Qt::UniqueConnection);
    connect(sceneWindow, &QWindow::heightChanged, this, &MpvVideoItem::syncWindowGeometry, Qt::UniqueConnection);
    connect(sceneWindow, &QWindow::visibilityChanged, this, &MpvVideoItem::syncWindowGeometry, Qt::UniqueConnection);

    if (!m_initialized) {
        AppLogger::info(QStringLiteral("player"), QStringLiteral("Initializing libmpv for native window id=%1").arg(m_nativeWindowId));
#ifdef Q_OS_MACOS
        m_initialized = m_controller.initializeOpenGl(m_nativeWindow);
#else
        m_initialized = m_controller.initialize(static_cast<qintptr>(m_nativeWindowId), m_preferVulkanVideoOutput);
#endif
    }
    syncWindowGeometry();
}

void MpvVideoItem::destroyNativeWindow()
{
    if (m_destroyingNativeWindow) return;
    QScopedValueRollback guard(m_destroyingNativeWindow, true);
    m_geometryAnimationTimer.stop();
    disconnectPictureInPictureWindow();
    m_pictureInPictureWindow.clear();
    m_initialized = false;
    // libmpv owns a child of the host window. Stop it while that host is alive,
    // and block reentrant playback/window creation until teardown completes.
    m_controller.shutdown();
#ifdef Q_OS_WIN
    if (m_nativeWindowId) {
        DestroyWindow(hwndFromId(m_nativeWindowId));
        m_nativeWindowId = 0;
    }
#else
    if (m_nativeWindow) {
        m_nativeWindow->hide();
        delete m_nativeWindow;
        m_nativeWindow = nullptr;
    }
    m_nativeWindowId = 0;
#endif
    m_lastNativeGeometry = {};
    m_lastNativeDevicePixelRatio = 0.0;
    m_targetNativeDevicePixelRatio = 1.0;
    m_currentNativeGeometry = {};
    m_targetNativeGeometry = {};
    m_nativeGeometryVelocity.fill(0.0);
}

void MpvVideoItem::hideNativeWindow()
{
#ifdef Q_OS_WIN
    if (m_nativeWindowId) {
        ShowWindow(hwndFromId(m_nativeWindowId), SW_HIDE);
    }
#else
    if (m_nativeWindow) {
        m_nativeWindow->hide();
    }
#endif
}

void MpvVideoItem::syncWindowGeometry()
{
    if (m_quitting || m_destroyingNativeWindow || !m_nativeWindowId || !window()) {
        return;
    }
    if (m_pictureInPictureWindow && sender() && sender() == window()) {
        return;
    }

#ifdef Q_OS_WIN
    const auto geometry = m_pictureInPictureWindow
        ? nativeVideoGeometry(m_pictureInPictureWindow, nullptr) : nativeVideoGeometry(window(), this);
    const auto targetGeometry = QRectF(QRect(geometry.topLeft, geometry.size));
    const auto targetDevicePixelRatio = geometry.devicePixelRatio;
#else
    const auto size = m_pictureInPictureWindow ? m_pictureInPictureWindow->size() : this->size().toSize();
    const auto topLeft = m_pictureInPictureWindow ? QPoint() : mapToScene(QPointF(0, 0)).toPoint();
    const auto targetGeometry = QRectF(QRect(topLeft, size));
    const auto targetDevicePixelRatio = qreal { 1.0 };
#endif

    const auto shouldBeVisible = isVisible() && (m_pictureInPictureWindow || (width() > 0 && height() > 0));
    if (!shouldBeVisible) {
        m_geometryAnimationTimer.stop();
        hideNativeWindow();
        return;
    }

    m_targetNativeGeometry = targetGeometry;
    m_targetNativeDevicePixelRatio = targetDevicePixelRatio;
    if (m_pictureInPictureWindow || m_currentNativeGeometry.isEmpty() || m_lastNativeGeometry.isEmpty()) {
        m_currentNativeGeometry = targetGeometry;
        m_nativeGeometryVelocity.fill(0.0);
        applyWindowGeometry(roundedGeometry(m_currentNativeGeometry), m_targetNativeDevicePixelRatio);
        return;
    }

    const auto geometryAtTarget = roundedGeometry(m_currentNativeGeometry) == roundedGeometry(m_targetNativeGeometry);
    if (!geometryAtTarget && !m_geometryAnimationTimer.isActive()) {
        m_geometryAnimationClock.restart();
        m_geometryAnimationTimer.start();
    }
    applyWindowGeometry(roundedGeometry(m_currentNativeGeometry), m_targetNativeDevicePixelRatio);
}

void MpvVideoItem::advanceWindowGeometryAnimation()
{
    if (!m_nativeWindowId || m_targetNativeGeometry.isEmpty()) {
        m_geometryAnimationTimer.stop();
        return;
    }

    const auto elapsedSeconds = m_geometryAnimationClock.isValid()
        ? static_cast<qreal>(m_geometryAnimationClock.restart()) / 1000.0
        : static_cast<qreal>(nativeResizeFrameIntervalMs) / 1000.0;
    const auto deltaSeconds = std::clamp(elapsedSeconds,
                                         static_cast<qreal>(0.001),
                                         static_cast<qreal>(nativeResizeMaximumFrameSeconds));

    const std::array currentValues {
        m_currentNativeGeometry.x(),
        m_currentNativeGeometry.y(),
        m_currentNativeGeometry.width(),
        m_currentNativeGeometry.height(),
    };
    const std::array targetValues {
        m_targetNativeGeometry.x(),
        m_targetNativeGeometry.y(),
        m_targetNativeGeometry.width(),
        m_targetNativeGeometry.height(),
    };
    std::array<qreal, 4> nextValues {};
    auto settled = true;
    for (std::size_t index = 0; index < nextValues.size(); ++index) {
        nextValues[index] = smoothDamp(currentValues[index],
                                       targetValues[index],
                                       m_nativeGeometryVelocity[index],
                                       deltaSeconds);
        settled = settled &&
            std::abs(nextValues[index] - targetValues[index]) <= nativeResizeSnapDistance &&
            std::abs(m_nativeGeometryVelocity[index]) <= nativeResizeSnapVelocity;
    }

    if (settled) {
        nextValues = targetValues;
        m_nativeGeometryVelocity.fill(0.0);
        m_geometryAnimationTimer.stop();
    }
    m_currentNativeGeometry = QRectF(nextValues[0], nextValues[1], nextValues[2], nextValues[3]);
    applyWindowGeometry(roundedGeometry(m_currentNativeGeometry), m_targetNativeDevicePixelRatio);
}

void MpvVideoItem::applyWindowGeometry(const QRect& geometry, qreal devicePixelRatio)
{
#ifdef Q_OS_WIN
    auto hwnd = hwndFromId(m_nativeWindowId);
    const auto windowWasVisible = IsWindowVisible(hwnd) != FALSE;
    const auto geometryChanged = geometry != m_lastNativeGeometry ||
        !qFuzzyCompare(m_lastNativeDevicePixelRatio + 1.0, devicePixelRatio + 1.0);
    if (!geometryChanged && windowWasVisible) {
        return;
    }

    auto flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOZORDER;
    if (!windowWasVisible) {
        flags |= SWP_SHOWWINDOW;
    }
    if (SetWindowPos(hwnd,
                     nullptr,
                     geometry.x(),
                     geometry.y(),
                     geometry.width(),
                     geometry.height(),
                     flags)) {
        m_lastNativeGeometry = geometry;
        m_lastNativeDevicePixelRatio = devicePixelRatio;
        if (!windowWasVisible) {
            // Publish an opaque backing surface on first show, even while the
            // upstream video is still loading. Do not force erases per resize.
            RedrawWindow(hwnd, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_NOCHILDREN);
        }
    }
#else
    if (!m_nativeWindow) return;
    const auto windowWasVisible = m_nativeWindow->isVisible();
    if (m_nativeWindow->geometry() != geometry) {
        m_nativeWindow->setGeometry(geometry);
    }
    if (!windowWasVisible) {
        m_nativeWindow->show();
        m_nativeWindow->raise();
    }
#endif
}

void MpvVideoItem::refreshNativeWindow()
{
    if (m_quitting || m_destroyingNativeWindow || !m_nativeWindowId || !isVisible()) {
        return;
    }

    syncWindowGeometry();
#ifdef Q_OS_WIN
    auto hwnd = hwndFromId(m_nativeWindowId);
    SetWindowPos(hwnd,
                 nullptr,
                 0,
                 0,
                 0,
                 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd, nullptr, FALSE);
#else
    if (!m_nativeWindow) return;
    m_nativeWindow->hide();
    m_nativeWindow->show();
    m_nativeWindow->raise();
#endif
    AppLogger::info(QStringLiteral("player"), QStringLiteral("Refreshed native mpv child window"));
    emit nativeWindowUpdated();
    QTimer::singleShot(0, this, [this] {
        if (m_quitting || m_destroyingNativeWindow) return;
        syncWindowGeometry();
        if (m_nativeWindowId && isVisible()) {
#ifdef Q_OS_WIN
            auto hwnd = hwndFromId(m_nativeWindowId);
            SetWindowPos(hwnd,
                         nullptr,
                         0,
                         0,
                         0,
                         0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            InvalidateRect(hwnd, nullptr, FALSE);
#else
            if (m_nativeWindow) {
                m_nativeWindow->show();
                m_nativeWindow->raise();
            }
#endif
            emit nativeWindowUpdated();
        }
    });
}

void MpvVideoItem::scheduleNativeWindowRefresh()
{
    refreshNativeWindow();
    QTimer::singleShot(120, this, &MpvVideoItem::refreshNativeWindow);
    QTimer::singleShot(500, this, &MpvVideoItem::refreshNativeWindow);
}

QString MpvVideoItem::sourceString() const
{
    if (m_source.isLocalFile()) {
        return m_source.toLocalFile();
    }
    return m_source.toString(QUrl::FullyEncoded);
}
