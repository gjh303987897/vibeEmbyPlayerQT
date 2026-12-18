#pragma once

#include "services/navidrome/NavidromeClient.h"

#include <QCache>
#include <QSet>
#include <QTemporaryFile>
#include <QVariantMap>

class NavidromeViewModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QVariantMap page READ page NOTIFY changed)
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
public:
    void signIn(const ServerConfig& server, const QString& password, std::function<void(QString)> done);
    void reset();
    bool active() const { return m_active; }
    bool busy() const { return m_busy; }
    QVariantMap page() const { return m_page; }
    QVariantList queue() const { return m_queue; }
    const ServerConfig& server() const { return m_client.server(); }
    QUrl streamUrl(int index) const;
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
    // Cost is in KiB, with a 256 KiB minimum to also bound the file count.
    QCache<QString, QTemporaryFile> m_art{64 * 1024};
    QSet<QString> m_fetching;
    QSet<QString> m_starring;
};
