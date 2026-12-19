#include "NavidromeViewModel.h"

#include <QFutureWatcher>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QtConcurrentRun>
#include <algorithm>

namespace {
constexpr int pageSize = 36;

QVariantMap itemData(const QJsonObject& obj, const QString& kind)
{
    return {{"id", obj.value("id").toString()}, {"kind", kind},
            {"name", obj.value(kind == "song" ? "title" : "name").toString()},
            {"artist", obj.value("artist").toString()}, {"album", obj.value("album").toString()},
            {"cover", obj.value("coverArt").toString()}, {"duration", obj.value("duration").toInt()},
            {"genre", obj.value("genre").toString()}, {"year", obj.value("year").toInt()},
            {"count", obj.value(kind == "artist" ? "albumCount" : "songCount").toInt()},
            {"starred", !obj.value("starred").toString().isEmpty()}};
}

void appendItems(QVariantList& list, const QJsonArray& items, const QString& kind, int limit = -1)
{
    for (const auto& value : items) {
        if (limit == 0) break;
        const auto obj = value.toObject();
        if (obj.value("id").toString().isEmpty()) continue;
        list.append(itemData(obj, kind));
        --limit;
    }
}
}

void NavidromeViewModel::signIn(const ServerConfig& server, const QString& password, std::function<void(QString)> done)
{
    reset();
    connect(&m_client, &NavidromeClient::traffic, this, &NavidromeViewModel::traffic, Qt::UniqueConnection);
    m_client.configure(server, password);
    m_client.request("ping", {}, [this, done = std::move(done)](NavidromeClient::Result result) {
        if (!result) {
            m_client.reset();
            done(result.error());
            return;
        }
        m_active = true;
        emit changed();
        done({});
        if (m_active) browse("newest");
    });
}

void NavidromeViewModel::reset()
{
    ++m_revision;
    m_client.reset();
    m_active = false;
    m_location = {};
    m_page.clear();
    m_localTiles.clear();
    m_history.clear();
    m_queue.clear();
    m_lyricsVisible = false;
    setPlayingSong({});
    m_fetching.clear();
    m_starring.clear();
    setBusy(false);
    emit changed();
    emit queueChanged();
    m_art.clear();
}

void NavidromeViewModel::setBusy(bool value)
{
    if (m_busy == value) return;
    m_busy = value;
    emit busyChanged();
}

void NavidromeViewModel::browse(const QString& section)
{
    if (section != "newest" && section != "albums" && section != "artists"
        && section != "playlists" && section != "favorites" && section != "frequent") return;
    load({.section = section});
}

void NavidromeViewModel::search(const QString& query)
{
    const auto text = query.trimmed();
    if (text.isEmpty()) browse("newest");
    else load({.section = "search", .query = text}, m_location.section != "search");
}

void NavidromeViewModel::openTile(int index, bool autoplay)
{
    const auto item = m_page.value("tiles").toList().value(index).toMap();
    if (item.isEmpty()) return;
    load({.section = item.value("kind").toString(), .item = item}, true, autoplay);
}

bool NavidromeViewModel::back()
{
    if (m_busy) {
        ++m_revision;
        setBusy(false);
        if (!m_page.isEmpty()) return true;
    }
    if (m_history.isEmpty()) return false;
    auto previous = m_history.takeLast();
    load(previous);
    return true;
}

void NavidromeViewModel::refresh()
{
    if (m_location.section.isEmpty()) browse("newest");
    else load(m_location);
}

void NavidromeViewModel::changePage(int step)
{
    if ((step != -1 && step != 1) || (step == 1 && !m_page.value("more").toBool())) return;
    auto next = m_location;
    next.offset += step * pageSize;
    if (next.offset < 0) return;
    if (m_localTiles.isEmpty()) {
        load(next);
        return;
    }
    m_location = next;
    m_page["tiles"] = m_localTiles.mid(next.offset, pageSize);
    m_page["number"] = next.offset / pageSize + 1;
    m_page["more"] = next.offset + pageSize < m_localTiles.size();
    emit changed();
}

void NavidromeViewModel::load(Location location, bool push, bool autoplay)
{
    if (!m_active) return;
    const auto section = location.section;
    const auto id = location.item.value("id").toString();
    const auto offset = QString::number(location.offset);
    const auto size = QString::number(pageSize + 1);
    QString endpoint;
    NavidromeClient::Params params;
    if (section == "search") {
        endpoint = "search3";
        params = {{"query", location.query}, {"albumCount", size}, {"songCount", size}, {"artistCount", size},
                  {"albumOffset", offset}, {"songOffset", offset}, {"artistOffset", offset}};
    } else if (section == "artists") {
        endpoint = "getArtists";
    } else if (section == "playlists") {
        endpoint = "getPlaylists";
    } else if (section == "favorites") {
        endpoint = "getStarred2";
    } else if (!id.isEmpty()) {
        endpoint = section == "album" ? "getAlbum" : section == "artist" ? "getArtist" : "getPlaylist";
        params = {{"id", id}};
    } else {
        endpoint = "getAlbumList2";
        params = {{"type", section == "albums" ? "alphabeticalByName" : section}, {"size", size}, {"offset", offset}};
    }

    setBusy(true);
    const auto revision = ++m_revision;
    m_client.request(endpoint, params, [this, revision, location, section, push, autoplay](NavidromeClient::Result result) mutable {
        if (revision != m_revision) return;
        setBusy(false);
        if (!result) {
            emit failed(result.error());
            return;
        }
        QVariantMap detail;
        QVariantList tiles, songs;
        bool more = false;
        if (section == "artists") {
            for (const auto& group : result->value("artists").toObject().value("index").toArray())
                appendItems(tiles, group.toObject().value("artist").toArray(), "artist");
        } else if (section == "playlists") {
            appendItems(tiles, result->value("playlists").toObject().value("playlist").toArray(), "playlist");
        } else if (section == "favorites" || section == "search") {
            const auto group = result->value(section == "favorites" ? "starred2" : "searchResult3").toObject();
            for (const auto& kind : {QString("album"), QString("artist"), QString("song")}) {
                const auto rows = group.value(kind).toArray();
                const bool paged = section == "search";
                more |= paged && rows.size() > pageSize;
                appendItems(kind == "song" ? songs : tiles, rows, kind, paged ? pageSize : -1);
            }
        } else if (!location.item.isEmpty()) {
            const auto doc = result->value(section).toObject();
            if (doc.value("id").toString() != location.item.value("id").toString()) {
                emit failed("invalid");
                return;
            }
            detail = itemData(doc, section);
            if (section == "artist") appendItems(tiles, doc.value("album").toArray(), "album");
            else appendItems(songs, doc.value(section == "album" ? "song" : "entry").toArray(), "song");
            if (detail.value("cover").toString().isEmpty()) detail["cover"] = location.item.value("cover");
            for (auto& song : songs) {
                auto map = song.toMap();
                if (map.value("cover").toString().isEmpty()) map["cover"] = detail.value("cover");
                if (section == "album") {
                    if (map.value("album").toString().isEmpty()) map["album"] = detail.value("name");
                    if (map.value("artist").toString().isEmpty()) map["artist"] = detail.value("artist");
                    if (map.value("genre").toString().isEmpty()) map["genre"] = detail.value("genre");
                    if (!map.value("year").toInt()) map["year"] = detail.value("year");
                }
                song = map;
            }
        } else {
            const auto albums = result->value("albumList2").toObject().value("album").toArray();
            more = albums.size() > pageSize;
            appendItems(tiles, albums, "album", pageSize);
        }
        // Artists, playlists and stars have no server-side paging. Bound the
        // number of live QML delegates and cover transfers just like albums.
        m_localTiles.clear();
        if (section == "artists" || section == "artist" || section == "playlists" || section == "favorites") {
            if (location.offset >= tiles.size()) location.offset = 0;
            if (tiles.size() > pageSize) {
                m_localTiles = std::move(tiles);
                tiles = m_localTiles.mid(location.offset, pageSize);
                more = location.offset + pageSize < m_localTiles.size();
            }
        }
        if (push && !m_location.section.isEmpty()) m_history.append(m_location);
        if (!push && location.item.isEmpty() && section != "search") m_history.clear();
        m_location = location;
        m_page = {{"section", section}, {"query", location.query}, {"detail", detail}, {"tiles", tiles},
                  {"songs", songs}, {"more", more}, {"number", location.offset / pageSize + 1},
                  {"parent", m_history.isEmpty() ? section : m_history.first().section}};
        emit changed();
        if (autoplay && !songs.isEmpty()) play(0, false);
    });
}

void NavidromeViewModel::play(int index, bool shuffle)
{
    auto tracks = m_page.value("songs").toList();
    if (!m_active || index < 0 || index >= tracks.size()) return;
    if (shuffle) std::shuffle(tracks.begin(), tracks.end(), *QRandomGenerator::global());
    m_queue = std::move(tracks);
    emit queueChanged();
    emit playRequested(shuffle ? 0 : index);
}

QUrl NavidromeViewModel::streamUrl(int index) const
{
    return m_client.streamUrl(m_queue.value(index).toMap().value("id").toString());
}

void NavidromeViewModel::setPlayingSong(const QString& id)
{
    if (m_playingSong == id) return;
    ++m_lyricsRevision;
    m_playingSong = id;
    m_lyrics = {};
    m_lyricsState = "idle";
    if (m_lyricsVisible && !id.isEmpty()) loadLyrics();
    else emit lyricsChanged();
}

void NavidromeViewModel::setLyricsVisible(bool visible)
{
    m_lyricsVisible = visible;
    if (visible && m_lyricsState == "idle") loadLyrics();
}

void NavidromeViewModel::loadLyrics()
{
    if (!m_active || m_playingSong.isEmpty() || (m_lyricsState != "idle" && m_lyricsState != "error")) return;
    const auto revision = ++m_lyricsRevision;
    m_lyricsState = "loading";
    emit lyricsChanged();
    m_client.request("getLyricsBySongId", {{"id", m_playingSong}, {"enhanced", "true"}},
                     [this, revision](NavidromeClient::Result result) {
        if (revision != m_lyricsRevision) return;
        if (!result) {
            m_lyricsState = "error";
            emit lyricsChanged();
            return;
        }
        auto* watcher = new QFutureWatcher<NavidromeLyrics>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, revision] {
            watcher->deleteLater();
            if (revision != m_lyricsRevision) return;
            m_lyrics = watcher->future().takeResult();
            m_lyricsState = m_lyrics.timed() ? "timed" : m_lyrics.lines().isEmpty() ? "empty" : "plain";
            emit lyricsChanged();
        });
        watcher->setFuture(QtConcurrent::run(&NavidromeLyrics::fromResponse, std::move(*result)));
    });
}

QString NavidromeViewModel::highlightedLyric(int index, int length, const QColor& pending) const
{
    const auto text = m_lyrics.lines().value(index);
    length = std::clamp(length, 0, int(text.size()));
    // StyledText must never interpret server text as tags or image URLs.
    return text.left(length).toHtmlEscaped() + "<font color=\"" + pending.name(QColor::HexArgb)
        + "\">" + text.mid(length).toHtmlEscaped() + "</font>";
}

void NavidromeViewModel::toggleFavorite(int index)
{
    const auto song = m_page.value("songs").toList().value(index).toMap();
    const auto id = song.value("id").toString();
    if (!m_active || id.isEmpty() || m_starring.contains(id)) return;
    const bool starred = song.value("starred").toBool();
    m_starring.insert(id);
    m_client.request(starred ? "unstar" : "star", {{"id", id}}, [this, id, starred](NavidromeClient::Result result) {
        m_starring.remove(id);
        if (!result) {
            emit failed(result.error());
            return;
        }
        auto songs = m_page.value("songs").toList();
        for (int i = songs.size() - 1; i >= 0; --i) {
            auto song = songs[i].toMap();
            if (song.value("id") != id) continue;
            song["starred"] = !starred;
            if (starred && m_location.section == "favorites") songs.removeAt(i);
            else songs[i] = song;
        }
        m_page["songs"] = songs;
        emit changed();
    });
}

QString NavidromeViewModel::artwork(const QString& id)
{
    if (!m_active || id.isEmpty() || m_fetching.contains(id)) return {};
    if (auto* file = m_art.object(id)) return QUrl::fromLocalFile(file->fileName()).toString();
    m_fetching.insert(id);
    m_client.artwork(id, [this, id](const QByteArray& bytes) {
        m_fetching.remove(id);
        if (bytes.isEmpty()) return;
        auto file = std::make_unique<QTemporaryFile>();
        if (!file->open() || file->write(bytes) != bytes.size() || !file->flush()) return;
        file->close();
        const auto url = QUrl::fromLocalFile(file->fileName()).toString();
        m_art.insert(id, file.release(), std::max(256, int((bytes.size() + 1023) / 1024)));
        emit artworkReady(id, url);
    });
    return {};
}
