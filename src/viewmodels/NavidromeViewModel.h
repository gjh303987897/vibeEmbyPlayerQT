#pragma once

#include "services/navidrome/NavidromeClient.h"
#include "services/navidrome/NavidromeLyrics.h"

#include <QCache>
#include <QColor>
#include <QSet>
#include <QTemporaryFile>
#include <QVariantMap>

class NavidromeViewModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QVariantMap page READ page NOTIFY changed)
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(QStringList lyrics READ lyrics NOTIFY lyricsChanged)
    Q_PROPERTY(QString lyricsState READ lyricsState NOTIFY lyricsChanged)
public:
    void signIn(const ServerConfig& server, const QString& password, std::function<void(QString)> done);
    void reset();
    bool active() const { return m_active; }
    bool busy() const { return m_busy; }
    QVariantMap page() const { return m_page; }
    QVariantList queue() const { return m_queue; }
    const ServerConfig& server() const { return m_client.server(); }
    QUrl streamUrl(int index) const;
    void setPlayingSong(const QString& id);
    QStringList lyrics() const { return m_lyrics.lines(); }
    QString lyricsState() const { return m_lyricsState; }
    Q_INVOKABLE void setLyricsVisible(bool visible);
    Q_INVOKABLE void loadLyrics();
    Q_INVOKABLE int lyricIndex(double seconds) const { return m_lyrics.lineAt(seconds); }
    Q_INVOKABLE double lyricTime(int index) const { return m_lyrics.timeAt(index); }
    Q_INVOKABLE int sungLength(int index, double seconds) const { return m_lyrics.sungLength(index, seconds); }
    Q_INVOKABLE QString highlightedLyric(int index, int length, const QColor& pending) const;
    bool back();
    Q_INVOKABLE void browse(const QString& section);
    Q_INVOKABLE void search(const QString& query);
    Q_INVOKABLE void openTile(int index, bool play = false);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void changePage(int step);
    Q_INVOKABLE void play(int index, bool shuffle);
    Q_INVOKABLE void toggleFavorite(int index);
    Q_INVOKABLE QString artwork(const QString& id);

signals:
    void changed();
    void busyChanged();
    void queueChanged();
    void lyricsChanged();
    void playRequested(int index);
    void failed(const QString& reason);
    void artworkReady(const QString& id, const QString& url);
    void traffic(qint64 bytes);

private:
    struct Location {
        QString section;
        QString query;
        QVariantMap item;
        int offset = 0;
    };
    void load(Location location, bool push = false, bool autoplay = false);
    void setBusy(bool busy);
    NavidromeClient m_client;
    bool m_active = false;
    bool m_busy = false;
    quint64 m_revision = 0;
    Location m_location;
    QList<Location> m_history;
    QVariantMap m_page;
    QVariantList m_localTiles;
    QVariantList m_queue;
    QString m_playingSong;
    NavidromeLyrics m_lyrics;
    QString m_lyricsState = "idle";
    bool m_lyricsVisible = false;
    quint64 m_lyricsRevision = 0;
    // Cost is in KiB, with a 256 KiB minimum to also bound the file count.
    QCache<QString, QTemporaryFile> m_art{64 * 1024};
    QSet<QString> m_fetching;
    QSet<QString> m_starring;
};
