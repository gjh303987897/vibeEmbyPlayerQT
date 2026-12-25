#pragma once

#include "player/AutomaticVideoOutputSelector.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QtGlobal>
#include <atomic>
#include <memory>
#include <vector>

struct mpv_handle;
struct mpv_render_context;
class QOpenGLContext;
class QWindow;

struct TrackInfo {
    int id { -1 };
    int ffmpegIndex { -1 };
    QString type;
    QString title;
    QString language;
    QString codec;
    bool selected { false };
    bool operator==(const TrackInfo&) const = default;
};

class TrackListModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        TypeRole,
        TitleRole,
        LanguageRole,
        CodecRole,
        SelectedRole,
        DisplayNameRole,
    };

    explicit TrackListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int count() const;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setTracks(std::vector<TrackInfo> tracks);
    const TrackInfo* trackAt(int row) const;

signals:
    void countChanged();

private:
    std::vector<TrackInfo> m_tracks;
};

class PlayerController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool paused READ paused NOTIFY playbackStateChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY playbackStateChanged)
    Q_PROPERTY(bool buffering READ buffering NOTIFY playbackStateChanged)
    Q_PROPERTY(int bufferingProgress READ bufferingProgress NOTIFY playbackStateChanged)
    Q_PROPERTY(bool seeking READ seeking NOTIFY playbackStateChanged)
    Q_PROPERTY(double position READ position NOTIFY playbackStateChanged)
    Q_PROPERTY(double duration READ duration NOTIFY playbackStateChanged)
    Q_PROPERTY(int volume READ volume NOTIFY volumeChanged)
    Q_PROPERTY(double speed READ speed NOTIFY speedChanged)
    Q_PROPERTY(QString videoResolution READ videoResolution NOTIFY videoInfoChanged)
    Q_PROPERTY(QString videoCodec READ videoCodec NOTIFY videoInfoChanged)
    Q_PROPERTY(QString videoFrameRate READ videoFrameRate NOTIFY videoInfoChanged)
    Q_PROPERTY(QString videoBitrate READ videoBitrate NOTIFY videoInfoChanged)
    Q_PROPERTY(QString audioTitle READ audioTitle NOTIFY audioMetadataChanged)
    Q_PROPERTY(QString audioArtist READ audioArtist NOTIFY audioMetadataChanged)
    Q_PROPERTY(QString audioAlbum READ audioAlbum NOTIFY audioMetadataChanged)
    Q_PROPERTY(QString audioGenre READ audioGenre NOTIFY audioMetadataChanged)
    Q_PROPERTY(QString audioDate READ audioDate NOTIFY audioMetadataChanged)
    Q_PROPERTY(QString audioTrack READ audioTrack NOTIFY audioMetadataChanged)
    Q_PROPERTY(QUrl audioCoverUrl READ audioCoverUrl NOTIFY audioCoverChanged)
    Q_PROPERTY(double cacheDurationSeconds READ cacheDurationSeconds NOTIFY cacheStatsChanged)
    Q_PROPERTY(double currentFrameRate READ currentFrameRate NOTIFY playbackMetricsChanged)
    Q_PROPERTY(qint64 networkSpeedBytesPerSecond READ networkSpeedBytesPerSecond NOTIFY playbackMetricsChanged)
    Q_PROPERTY(TrackListModel* subtitleTracks READ subtitleTracks CONSTANT)
    Q_PROPERTY(TrackListModel* audioTracks READ audioTracks CONSTANT)

public:
    explicit PlayerController(QObject* parent = nullptr);
    ~PlayerController() override;

    bool initialize(qintptr windowId, bool preferVulkanVideoOutput = false);
    // libmpv's macOS video outputs ignore `wid` and always open their own
    // NSWindow, so macOS draws video through the libmpv OpenGL render API
    // into `surface` (a QWindow with QSurface::OpenGLSurface). The controller
    // owns the OpenGL context and the mpv render context; the caller calls
    // renderOpenGlFrame() on the GUI thread on renderFrameRequested/expose.
    bool initializeOpenGl(QWindow* surface);
    void renderOpenGlFrame();
    bool initializeHeadless(bool enableAudioOutput = false);
    void setLiveStream(bool enabled);
    void setPictureInPictureActive(bool active);
    bool hardwareDecoding() const { return m_hardwareDecoding; }
    void setHardwareDecoding(bool enabled);
    bool smoothInterpolation() const { return m_smoothInterpolation; }
    void setSmoothInterpolation(bool enabled);
    QString videoAspectMode() const { return m_videoAspectMode; }
    void setVideoAspectMode(const QString& mode);
    bool loopFile() const { return m_loopFile; }
    void setLoopFile(bool enabled);
    double subtitleScale() const { return m_subtitleScale; }
    void setSubtitleScale(double scale);
    double subtitleDelay() const { return m_subtitleDelay; }
    void setSubtitleDelay(double seconds);
    double audioDelay() const { return m_audioDelay; }
    void setAudioDelay(double seconds);
    bool paused() const;
    bool loading() const;
    bool buffering() const;
    int bufferingProgress() const;
    bool seeking() const;
    double position() const;
    double duration() const;
    int volume() const;
    double speed() const;
    QString videoResolution() const;
    QString videoCodec() const;
    QString videoFrameRate() const;
    QString videoBitrate() const;
    QString audioTitle() const;
    QString audioArtist() const;
    QString audioAlbum() const;
    QString audioGenre() const;
    QString audioDate() const;
    QString audioTrack() const;
    QUrl audioCoverUrl() const;
    double cacheDurationSeconds() const;
    double currentFrameRate() const;
    qint64 networkSpeedBytesPerSecond() const;
    // Automatic GPU API selection (Windows embedded video only).
    // The memory is "v1;<hardware signature>;<api>" (see
    // AutomaticVideoOutputSelector.h); set it before initialize().
    QString videoOutputMemory() const;
    void setVideoOutputMemory(const QString& memory);
    // Non-empty while a short "switched/restored to <backend>" notice should
    // be shown: kind is "switched" or "restored", backend is a display name.
    QString videoOutputNoticeKind() const;
    QString videoOutputNoticeBackend() const;
    void dismissVideoOutputNotice();
    TrackListModel* subtitleTracks();
    TrackListModel* audioTracks();

    Q_INVOKABLE void playUrl(const QString& url,
                             double startSeconds = 0.0,
                             const QString& httpUsername = {},
                             const QString& httpPassword = {},
                             bool allowInsecureTls = false,
                             int preferredSubtitleStreamIndex = -1,
                             bool localEncryptedPlayback = false);
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void seekRelative(double seconds);
    Q_INVOKABLE void seekAbsolute(double seconds);
    Q_INVOKABLE void setVolume(int volume);
    Q_INVOKABLE void setSpeed(double speed);
    void loadExternalSubtitle(const QString& filePath);
    Q_INVOKABLE void selectSubtitleTrack(int row);
    Q_INVOKABLE void selectAudioTrack(int row);
    void shutdown();

signals:
    void errorOccurred(const QString& message);
    void playbackStateChanged();
    void volumeChanged();
    void speedChanged();
    void playbackOptionsChanged();
    void videoInfoChanged();
    void audioMetadataChanged();
    void audioCoverChanged();
    void cacheStatsChanged();
    void playbackMetricsChanged();
    void videoOutputNoticeChanged();
    // Emitted when automatic selection learned a better API for this machine.
    void videoOutputLearned(const QString& memory);
    void tracksChanged();
    void videoOutputChanged();
    // A new OpenGL video frame is available (render API mode only).
    void renderFrameRequested();
    void playbackRestarted();
    void playbackEnded(double positionSeconds, bool reachedEnd, bool failed);
    void playbackNetworkBytes(qint64 bytesReceived);

private:
    void observeProperties();
    void applyVideoTimingProfile();
    void applyVideoAspectMode();
    void applyPlaybackOptionsToHandle();
    void processEvents();
    void samplePlaybackMetrics();
    void sampleVideoOutputDrops(qint64 elapsedMs);
    bool switchVideoOutputForCurrentFile(const QString& api);
    void learnVideoOutput(const QString& api);
    void setVideoOutputNotice(QString kind, QString backend);
    void finishVideoOutputSwitch();
    void resetVideoOutputSelection();
    void handlePropertyChange(const char* name, int format, void* data);
    void updateTracks();
    void updateVideoInfo(QString resolution, QString codec, QString frameRate, QString bitrate);
    void updateAudioMetadata();
    void updateAudioMetadata(const struct mpv_node& root);
    void setAudioMetadata(QString title,
                          QString artist,
                          QString album,
                          QString genre,
                          QString date,
                          QString track);
    void updateAudioCoverTrack(bool available);
    void captureAudioCover();
    void receiveAudioCover(const struct mpv_node& result);
    void scheduleAudioCoverCapture(int delayMs);
    void handleAudioCoverCaptureFailure(const QString& reason);
    void resetAudioCover();
    void updateCacheDuration(double seconds);
    void updatePlaybackMetrics(double frameRate, qint64 networkSpeedBytesPerSecond);
    void resetPlaybackState();
    static QString nodeString(const struct mpv_node& node);
    static int nodeInt(const struct mpv_node& node, int fallback = -1);
    static qint64 nodeInt64(const struct mpv_node& node, qint64 fallback = 0);
    static double nodeDouble(const struct mpv_node& node, double fallback = 0.0);
    static bool nodeBool(const struct mpv_node& node, bool fallback = false);
    bool command(const char** args);
    bool setProperty(const char* name, int format, void* value);
    bool initializeInternal(qintptr windowId, bool headless, bool preferVulkanVideoOutput);
    bool createOpenGlRenderContext();
    void freeOpenGlRenderContext();
    static void onRenderUpdate(void* context);

    mpv_handle* m_mpv { nullptr };
    mpv_render_context* m_renderContext { nullptr };
    std::unique_ptr<QOpenGLContext> m_glContext;
    QPointer<QWindow> m_glSurface;
    bool m_openGlRendering { false };
    std::atomic_bool m_renderUpdateQueued { false };
    qintptr m_windowId { 0 };
    bool m_headless { false };
    bool m_automaticVideoOutput { true };
    bool m_liveStream { false };
    bool m_pictureInPictureActive { false };
    bool m_hardwareDecoding { true };
    bool m_smoothInterpolation { true };
    QString m_videoAspectMode { QStringLiteral("fit") };
    bool m_loopFile { false };
    double m_subtitleScale { 1.0 };
    double m_subtitleDelay { 0.0 };
    double m_audioDelay { 0.0 };
    bool m_headlessAudioOutput { false };
    bool m_paused { false };
    bool m_loading { false };
    bool m_waitingForVideoOutput { false };
    bool m_buffering { false };
    bool m_seeking { false };
    int m_bufferingProgress { 0 };
    double m_position { 0.0 };
    double m_duration { 0.0 };
    int m_volume { 100 };
    double m_speed { 1.0 };
    QString m_videoResolution;
    QString m_videoCodec;
    QString m_videoFrameRate;
    QString m_videoBitrate;
    QString m_audioTitle;
    QString m_audioArtist;
    QString m_audioAlbum;
    QString m_audioGenre;
    QString m_audioDate;
    QString m_audioTrack;
    QUrl m_audioCoverUrl;
    QString m_audioCoverPath;
    QTemporaryDir m_audioCoverDirectory;
    quint64 m_audioCoverFileCounter { 0 };
    bool m_audioCoverTrackAvailable { false };
    bool m_audioCoverCapturePending { false };
    bool m_audioCoverCaptureExhausted { false };
    int m_audioCoverCaptureAttempts { 0 };
    quint64 m_audioCoverGeneration { 0 };
    quint64 m_audioCoverRequestCounter { 2000 };
    quint64 m_audioCoverRequest { 0 };
    double m_cacheDurationSeconds { -1.0 };
    AutomaticVideoOutputSelector m_videoOutputSelector;
    QString m_hardwareSignature;
    QString m_videoOutputMemory;
    QString m_learnedVideoOutputApi;
    QString m_trialOriginalApi;
    QString m_trialTargetApi;
    bool m_trialSwitchPending { false };
    QElapsedTimer m_trialSwitchElapsed;
    QString m_videoOutputNoticeKind;
    QString m_videoOutputNoticeBackend;
    double m_currentFrameRate { -1.0 };
    qint64 m_networkSpeedBytesPerSecond { -1 };
    QTimer m_eventTimer;
    QTimer m_playbackMetricsTimer;
    QElapsedTimer m_networkSampleElapsed;
    QElapsedTimer m_bufferingWithoutInput;
    bool m_networkStatsActive { false };
    bool m_networkPlayback { false };
    qint64 m_activePlaylistEntryId { -1 };
    qint64 m_requestedPlaylistEntryId { -1 };
    bool m_stopRequested { false };
    quint64 m_handleGeneration = 0;
    int m_preferredSubtitleStreamIndex { -1 };
    bool m_preferredSubtitleSelectionApplied { false };
    bool m_preferredSubtitleFileLoaded { false };
    TrackListModel m_subtitleTracks;
    TrackListModel m_audioTracks;
};
