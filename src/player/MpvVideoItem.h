#pragma once

#include "player/PlayerController.h"

#include <array>
#include <QElapsedTimer>
#include <QQuickItem>
#include <QPointer>
#include <QRect>
#include <QRectF>
#include <QTimer>
#include <QUrl>
#include <QWindow>
#include <QtQmlIntegration/qqmlintegration.h>

class MpvVideoItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(bool pictureInPictureSupported READ pictureInPictureSupported CONSTANT)
    Q_PROPERTY(double startPosition READ startPosition WRITE setStartPosition NOTIFY startPositionChanged)
    Q_PROPERTY(int preferredSubtitleStreamIndex READ preferredSubtitleStreamIndex WRITE setPreferredSubtitleStreamIndex NOTIFY preferredSubtitleStreamIndexChanged)
    Q_PROPERTY(QString httpUsername READ httpUsername WRITE setHttpUsername NOTIFY httpAuthChanged)
    Q_PROPERTY(QString httpPassword READ httpPassword WRITE setHttpPassword NOTIFY httpAuthChanged)
    Q_PROPERTY(bool allowInsecureTls READ allowInsecureTls WRITE setAllowInsecureTls NOTIFY httpAuthChanged)
    Q_PROPERTY(bool audioOnly READ audioOnly WRITE setAudioOnly NOTIFY audioOnlyChanged)
    Q_PROPERTY(bool localEncryptedPlayback READ localEncryptedPlayback WRITE setLocalEncryptedPlayback NOTIFY localEncryptedPlaybackChanged)
    Q_PROPERTY(bool liveStream READ liveStream WRITE setLiveStream NOTIFY liveStreamChanged)
    Q_PROPERTY(bool preferVulkanVideoOutput READ preferVulkanVideoOutput WRITE setPreferVulkanVideoOutput NOTIFY preferVulkanVideoOutputChanged)
    Q_PROPERTY(QString videoOutputMemory READ videoOutputMemory WRITE setVideoOutputMemory NOTIFY videoOutputMemoryChanged)
    Q_PROPERTY(QString videoOutputNoticeKind READ videoOutputNoticeKind NOTIFY videoOutputNoticeChanged)
    Q_PROPERTY(QString videoOutputNoticeBackend READ videoOutputNoticeBackend NOTIFY videoOutputNoticeChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY playbackStateChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY playbackStateChanged)
    Q_PROPERTY(bool buffering READ buffering NOTIFY playbackStateChanged)
    Q_PROPERTY(int bufferingProgress READ bufferingProgress NOTIFY playbackStateChanged)
    Q_PROPERTY(bool seeking READ seeking NOTIFY playbackStateChanged)
    Q_PROPERTY(double position READ position NOTIFY playbackStateChanged)
    Q_PROPERTY(double duration READ duration NOTIFY playbackStateChanged)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(double speed READ speed WRITE setSpeed NOTIFY speedChanged)
    Q_PROPERTY(bool hardwareDecoding READ hardwareDecoding WRITE setHardwareDecoding NOTIFY playbackOptionsChanged)
    Q_PROPERTY(bool smoothInterpolation READ smoothInterpolation WRITE setSmoothInterpolation NOTIFY playbackOptionsChanged)
    Q_PROPERTY(QString videoAspectMode READ videoAspectMode WRITE setVideoAspectMode NOTIFY playbackOptionsChanged)
    Q_PROPERTY(bool loopFile READ loopFile WRITE setLoopFile NOTIFY playbackOptionsChanged)
    Q_PROPERTY(double subtitleScale READ subtitleScale WRITE setSubtitleScale NOTIFY playbackOptionsChanged)
    Q_PROPERTY(double subtitleDelay READ subtitleDelay WRITE setSubtitleDelay NOTIFY playbackOptionsChanged)
    Q_PROPERTY(double audioDelay READ audioDelay WRITE setAudioDelay NOTIFY playbackOptionsChanged)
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
    explicit MpvVideoItem(QQuickItem* parent = nullptr);
    ~MpvVideoItem() override;

    QUrl source() const;
    bool pictureInPictureSupported() const;
    Q_INVOKABLE bool setPictureInPictureWindow(QWindow* target);
    void setSource(const QUrl& value);
    double startPosition() const;
    void setStartPosition(double value);
    int preferredSubtitleStreamIndex() const;
    void setPreferredSubtitleStreamIndex(int value);
    QString httpUsername() const;
    void setHttpUsername(const QString& value);
    QString httpPassword() const;
    void setHttpPassword(const QString& value);
    bool allowInsecureTls() const;
    void setAllowInsecureTls(bool value);
    bool audioOnly() const;
    void setAudioOnly(bool value);
    bool localEncryptedPlayback() const;
    bool liveStream() const;
    void setLiveStream(bool value);
    bool preferVulkanVideoOutput() const;
    void setPreferVulkanVideoOutput(bool enabled);
    QString videoOutputMemory() const;
    void setVideoOutputMemory(const QString& memory);
    QString videoOutputNoticeKind() const;
    QString videoOutputNoticeBackend() const;
    void setLocalEncryptedPlayback(bool value);
    bool paused() const;
    bool loading() const;
    bool buffering() const;
    int bufferingProgress() const;
    bool seeking() const;
    double position() const;
    double duration() const;
    int volume() const;
    double speed() const;
    bool hardwareDecoding() const;
    void setHardwareDecoding(bool enabled);
    bool smoothInterpolation() const;
    void setSmoothInterpolation(bool enabled);
    QString videoAspectMode() const;
    void setVideoAspectMode(const QString& mode);
    bool loopFile() const;
    void setLoopFile(bool enabled);
    double subtitleScale() const;
    void setSubtitleScale(double scale);
    double subtitleDelay() const;
    void setSubtitleDelay(double seconds);
    double audioDelay() const;
    void setAudioDelay(double seconds);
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
    TrackListModel* subtitleTracks();
    TrackListModel* audioTracks();

    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void dismissVideoOutputNotice();
    Q_INVOKABLE void seekRelative(double seconds);
    Q_INVOKABLE void seekAbsolute(double seconds);
    Q_INVOKABLE void setVolume(int volume);
    Q_INVOKABLE void setSpeed(double speed);
    Q_INVOKABLE void loadExternalSubtitle(const QUrl& url);
    Q_INVOKABLE void selectSubtitleTrack(int row);
    Q_INVOKABLE void selectAudioTrack(int row);

signals:
    void sourceChanged();
    void startPositionChanged();
    void preferredSubtitleStreamIndexChanged();
    void httpAuthChanged();
    void audioOnlyChanged();
    void localEncryptedPlaybackChanged();
    void liveStreamChanged();
    void preferVulkanVideoOutputChanged();
    void videoOutputMemoryChanged();
    void videoOutputNoticeChanged();
    // Automatic selection measured a better GPU API for this machine; the
    // owner should persist `memory` and feed it back through videoOutputMemory.
    void videoOutputLearned(const QString& memory);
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
    void tracksChanged();
    void nativeWindowUpdated();
    void playbackRestarted();
    void playbackStopped();
    void playbackEnded(double positionSeconds, bool reachedEnd, bool failed);
    void playbackNetworkBytes(qint64 bytesReceived);

protected:
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void ensureNativeWindow();
    bool reparentNativeWindow(QWindow* target);
    void disconnectPictureInPictureWindow();
    void schedulePictureInPictureGeometrySync();
    void destroyNativeWindow();
    void hideNativeWindow();
    void syncWindowGeometry();
    void advanceWindowGeometryAnimation();
    void applyWindowGeometry(const QRect& geometry, qreal devicePixelRatio);
    void refreshNativeWindow();
    void scheduleNativeWindowRefresh();
    QString sourceString() const;

    PlayerController m_controller;
    QPointer<QWindow> m_nativeWindow;
    QPointer<QWindow> m_pictureInPictureWindow;
    std::array<QMetaObject::Connection, 3> m_pipConnections {};
    bool m_pipGeometrySyncQueued { false };
    QTimer m_geometryAnimationTimer;
    QElapsedTimer m_geometryAnimationClock;
    QRectF m_currentNativeGeometry;
    QRectF m_targetNativeGeometry;
    std::array<qreal, 4> m_nativeGeometryVelocity {};
    QRect m_lastNativeGeometry;
    quintptr m_nativeWindowId { 0 };
    QUrl m_source;
    QString m_httpUsername;
    QString m_httpPassword;
    bool m_allowInsecureTls { false };
    bool m_audioOnly { false };
    bool m_localEncryptedPlayback { false };
    bool m_liveStream { false };
    bool m_preferVulkanVideoOutput { false };
    double m_startPosition { 0.0 };
    int m_preferredSubtitleStreamIndex { -1 };
    qreal m_lastNativeDevicePixelRatio { 0.0 };
    qreal m_targetNativeDevicePixelRatio { 1.0 };
    bool m_initialized { false };
    bool m_destroyingNativeWindow = false;
    bool m_quitting = false;
    bool m_pendingPlay { false };
};
