#include "services/webdav/WebDavLocalStore.h"

#include "utils/AppLogger.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <limits>

namespace {
constexpr int maxRecentVisitsPerService = 30;
constexpr int maxProgressRecordsPerService = 200;
constexpr int maxAudioMetaPerService = 1000;

QJsonObject progressToJson(const WebDavProgressRecord& r)
{
    return {
        { QStringLiteral("url"), r.canonicalUrl },
        { QStringLiteral("title"), r.title },
        { QStringLiteral("relativePath"), r.relativePath },
        { QStringLiteral("coverRemoteUrl"), r.coverRemoteUrl },
        { QStringLiteral("positionSeconds"), r.positionSeconds },
        { QStringLiteral("durationSeconds"), r.durationSeconds },
        { QStringLiteral("completed"), r.completed },
        { QStringLiteral("encryptedHls"), r.encryptedHls },
        { QStringLiteral("privacyMode"), r.privacyMode },
        { QStringLiteral("updatedAtEpochMs"), r.updatedAtEpochMs },
    };
}

WebDavProgressRecord progressFromJson(const QJsonObject& obj)
{
    WebDavProgressRecord r;
    r.canonicalUrl = obj.value(QStringLiteral("url")).toString();
    r.title = obj.value(QStringLiteral("title")).toString();
    r.relativePath = obj.value(QStringLiteral("relativePath")).toString();
    r.coverRemoteUrl = obj.value(QStringLiteral("coverRemoteUrl")).toString();
    r.positionSeconds = obj.value(QStringLiteral("positionSeconds")).toVariant().toLongLong();
    r.durationSeconds = obj.value(QStringLiteral("durationSeconds")).toVariant().toLongLong();
    r.completed = obj.value(QStringLiteral("completed")).toBool();
    r.encryptedHls = obj.value(QStringLiteral("encryptedHls")).toBool();
    r.privacyMode = obj.value(QStringLiteral("privacyMode")).toBool();
    r.updatedAtEpochMs = obj.value(QStringLiteral("updatedAtEpochMs")).toVariant().toLongLong();
    return r;
}

QJsonObject audioMetaToJson(const WebDavAudioMetaRecord& r)
{
    return {
        { QStringLiteral("url"), r.canonicalUrl },
        { QStringLiteral("title"), r.title },
        { QStringLiteral("artist"), r.artist },
        { QStringLiteral("album"), r.album },
        { QStringLiteral("durationSeconds"), r.durationSeconds },
        { QStringLiteral("updatedAtEpochMs"), r.updatedAtEpochMs },
    };
}

QJsonObject mediaMetaToJson(const WebDavMediaMetaRecord& r)
{
    return {
        { QStringLiteral("url"), r.canonicalUrl },
        { QStringLiteral("revision"), r.revision },
        { QStringLiteral("durationSeconds"), r.durationSeconds },
        { QStringLiteral("width"), r.width },
        { QStringLiteral("height"), r.height },
        { QStringLiteral("videoCodec"), r.videoCodec },
        { QStringLiteral("audioCodec"), r.audioCodec },
        { QStringLiteral("bitrate"), r.bitrate },
        { QStringLiteral("hdr"), r.hdr },
        { QStringLiteral("audioTrackCount"), r.audioTrackCount },
        { QStringLiteral("subtitleTrackCount"), r.subtitleTrackCount },
        { QStringLiteral("state"), r.state },
        { QStringLiteral("updatedAtEpochMs"), r.updatedAtEpochMs },
    };
}

WebDavMediaMetaRecord mediaMetaFromJson(const QJsonObject& obj)
{
    WebDavMediaMetaRecord r;
    r.canonicalUrl = obj.value(QStringLiteral("url")).toString();
    r.revision = obj.value(QStringLiteral("revision")).toString();
    r.durationSeconds = obj.value(QStringLiteral("durationSeconds")).toVariant().toLongLong();
    r.width = obj.value(QStringLiteral("width")).toInt();
    r.height = obj.value(QStringLiteral("height")).toInt();
    r.videoCodec = obj.value(QStringLiteral("videoCodec")).toString();
    r.audioCodec = obj.value(QStringLiteral("audioCodec")).toString();
    r.bitrate = obj.value(QStringLiteral("bitrate")).toVariant().toLongLong();
    r.hdr = obj.value(QStringLiteral("hdr")).toBool();
    r.audioTrackCount = obj.value(QStringLiteral("audioTrackCount")).toInt();
    r.subtitleTrackCount = obj.value(QStringLiteral("subtitleTrackCount")).toInt();
    r.state = obj.value(QStringLiteral("state")).toString();
    r.updatedAtEpochMs = obj.value(QStringLiteral("updatedAtEpochMs")).toVariant().toLongLong();
    return r;
}

WebDavAudioMetaRecord audioMetaFromJson(const QJsonObject& obj)
{
    WebDavAudioMetaRecord r;
    r.canonicalUrl = obj.value(QStringLiteral("url")).toString();
    r.title = obj.value(QStringLiteral("title")).toString();
    r.artist = obj.value(QStringLiteral("artist")).toString();
    r.album = obj.value(QStringLiteral("album")).toString();
    r.durationSeconds = obj.value(QStringLiteral("durationSeconds")).toVariant().toLongLong();
    r.updatedAtEpochMs = obj.value(QStringLiteral("updatedAtEpochMs")).toVariant().toLongLong();
    return r;
}

QJsonObject shortcutToJson(const WebDavShortcutRecord& r)
{
    return {
        { QStringLiteral("url"), r.canonicalUrl },
        { QStringLiteral("name"), r.name },
        { QStringLiteral("relativePath"), r.relativePath },
        { QStringLiteral("category"), r.category },
        { QStringLiteral("contentType"), r.contentType },
        { QStringLiteral("size"), r.size },
        { QStringLiteral("directory"), r.directory },
        { QStringLiteral("encryptedHls"), r.encryptedHls },
        { QStringLiteral("privacyMode"), r.privacyMode },
        { QStringLiteral("timestampEpochMs"), r.timestampEpochMs },
    };
}

WebDavShortcutRecord shortcutFromJson(const QJsonObject& obj)
{
    WebDavShortcutRecord r;
    r.canonicalUrl = obj.value(QStringLiteral("url")).toString();
    r.name = obj.value(QStringLiteral("name")).toString();
    r.relativePath = obj.value(QStringLiteral("relativePath")).toString();
    r.category = obj.value(QStringLiteral("category")).toString(QStringLiteral("file"));
    r.contentType = obj.value(QStringLiteral("contentType")).toString();
    r.size = obj.value(QStringLiteral("size")).toVariant().toLongLong();
    r.directory = obj.value(QStringLiteral("directory")).toBool();
    r.encryptedHls = obj.value(QStringLiteral("encryptedHls")).toBool();
    r.privacyMode = obj.value(QStringLiteral("privacyMode")).toBool();
    r.timestampEpochMs = obj.value(QStringLiteral("timestampEpochMs")).toVariant().toLongLong();
    return r;
}
}

WebDavLocalStore::WebDavLocalStore(QString storagePath)
    : m_storagePath(storagePath.isEmpty() ? defaultStoragePath() : std::move(storagePath))
{
}

QString WebDavLocalStore::defaultStoragePath()
{
    const auto dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("webdav-ui-state.json"));
}

void WebDavLocalStore::setStoragePath(QString storagePath)
{
    m_storagePath = storagePath.isEmpty() ? defaultStoragePath() : std::move(storagePath);
    m_loaded = false;
    m_services.clear();
}

void WebDavLocalStore::load()
{
    if (m_loaded) {
        return;
    }
    m_loaded = true;
    m_services.clear();

    QFile file(m_storagePath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return;
    }
    const auto doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        return;
    }
    const auto root = doc.object();
    const auto density = root.value(QStringLiteral("rowDensity")).toString();
    if (density == QStringLiteral("compact") || density == QStringLiteral("standard")) {
        m_rowDensity = density;
    }

    const auto servicesObj = root.value(QStringLiteral("services")).toObject();
    for (auto it = servicesObj.constBegin(); it != servicesObj.constEnd(); ++it) {
        if (!it.value().isObject()) continue;
        const auto obj = it.value().toObject();
        ServiceState state;

        const auto layouts = obj.value(QStringLiteral("layouts")).toObject();
        for (auto l = layouts.constBegin(); l != layouts.constEnd(); ++l) {
            state.layouts.insert(l.key(), l.value().toString());
        }
        const auto sortFields = obj.value(QStringLiteral("sortFields")).toObject();
        for (auto s = sortFields.constBegin(); s != sortFields.constEnd(); ++s) {
            state.sortFields.insert(s.key(), s.value().toString());
        }
        const auto sortAsc = obj.value(QStringLiteral("sortAscending")).toObject();
        for (auto s = sortAsc.constBegin(); s != sortAsc.constEnd(); ++s) {
            state.sortAscending.insert(s.key(), s.value().toBool(true));
        }

        for (const auto& entry : obj.value(QStringLiteral("progress")).toArray()) {
            auto r = progressFromJson(entry.toObject());
            if (!r.canonicalUrl.isEmpty()) {
                state.progress.insert(r.canonicalUrl, std::move(r));
            }
        }
        for (const auto& entry : obj.value(QStringLiteral("audioMeta")).toArray()) {
            auto r = audioMetaFromJson(entry.toObject());
            if (!r.canonicalUrl.isEmpty()) {
                state.audioMeta.insert(r.canonicalUrl, std::move(r));
            }
        }
        for (const auto& entry : obj.value(QStringLiteral("mediaMeta")).toArray()) {
            auto r = mediaMetaFromJson(entry.toObject());
            if (!r.canonicalUrl.isEmpty()) state.mediaMeta.insert(r.canonicalUrl, std::move(r));
        }
        for (const auto& entry : obj.value(QStringLiteral("favorites")).toArray()) {
            auto r = shortcutFromJson(entry.toObject());
            if (!r.canonicalUrl.isEmpty()) {
                state.favorites.insert(r.canonicalUrl, std::move(r));
            }
        }
        for (const auto& entry : obj.value(QStringLiteral("recentVisits")).toArray()) {
            auto r = shortcutFromJson(entry.toObject());
            if (!r.canonicalUrl.isEmpty()) {
                state.recentVisits.push_back(std::move(r));
            }
        }
        m_services.insert(it.key(), std::move(state));
    }
}

void WebDavLocalStore::save() const
{
    if (m_storagePath.isEmpty()) {
        return;
    }
    const QFileInfo info(m_storagePath);
    QDir().mkpath(info.absolutePath());

    QJsonObject servicesObj;
    for (auto it = m_services.constBegin(); it != m_services.constEnd(); ++it) {
        const auto& state = it.value();
        QJsonObject obj;

        QJsonObject layouts;
        for (auto l = state.layouts.constBegin(); l != state.layouts.constEnd(); ++l) {
            layouts.insert(l.key(), l.value());
        }
        obj.insert(QStringLiteral("layouts"), layouts);

        QJsonObject sortFields;
        for (auto s = state.sortFields.constBegin(); s != state.sortFields.constEnd(); ++s) {
            sortFields.insert(s.key(), s.value());
        }
        obj.insert(QStringLiteral("sortFields"), sortFields);

        QJsonObject sortAsc;
        for (auto s = state.sortAscending.constBegin(); s != state.sortAscending.constEnd(); ++s) {
            sortAsc.insert(s.key(), s.value());
        }
        obj.insert(QStringLiteral("sortAscending"), sortAsc);

        QJsonArray progressArr;
        for (const auto& r : state.progress) {
            progressArr.append(progressToJson(r));
        }
        obj.insert(QStringLiteral("progress"), progressArr);

        QJsonArray audioArr;
        for (const auto& r : state.audioMeta) {
            audioArr.append(audioMetaToJson(r));
        }
        obj.insert(QStringLiteral("audioMeta"), audioArr);

        QJsonArray mediaArr;
        for (const auto& r : state.mediaMeta) mediaArr.append(mediaMetaToJson(r));
        obj.insert(QStringLiteral("mediaMeta"), mediaArr);

        QJsonArray favArr;
        for (const auto& r : state.favorites) {
            favArr.append(shortcutToJson(r));
        }
        obj.insert(QStringLiteral("favorites"), favArr);

        QJsonArray recentArr;
        for (const auto& r : state.recentVisits) {
            recentArr.append(shortcutToJson(r));
        }
        obj.insert(QStringLiteral("recentVisits"), recentArr);

        servicesObj.insert(it.key(), obj);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("rowDensity"), m_rowDensity);
    root.insert(QStringLiteral("services"), servicesObj);

    QSaveFile file(m_storagePath);
    if (!file.open(QIODevice::WriteOnly)) {
        AppLogger::warning(QStringLiteral("webdav"), QStringLiteral("Unable to open WebDAV local store for writing"));
        return;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!file.commit()) {
        AppLogger::warning(QStringLiteral("webdav"), QStringLiteral("Unable to commit WebDAV local store"));
    }
}

QString WebDavLocalStore::layoutFor(const QString& serviceId, const QString& section, const QString& fallback) const
{
    const auto it = m_services.constFind(serviceId);
    if (it == m_services.constEnd()) return fallback;
    const auto layout = it->layouts.value(section);
    return (layout == QStringLiteral("list") || layout == QStringLiteral("grid")) ? layout : fallback;
}

void WebDavLocalStore::setLayoutFor(const QString& serviceId, const QString& section, const QString& layout)
{
    load();
    if (serviceId.isEmpty() || (layout != QStringLiteral("list") && layout != QStringLiteral("grid"))) return;
    auto& state = m_services[serviceId];
    if (state.layouts.value(section) == layout) return;
    state.layouts.insert(section, layout);
    save();
}

void WebDavLocalStore::setRowDensity(const QString& density)
{
    load();
    const auto normalized = density == QStringLiteral("compact")
        ? QStringLiteral("compact") : QStringLiteral("standard");
    if (m_rowDensity == normalized) return;
    m_rowDensity = normalized;
    save();
}

QString WebDavLocalStore::sortFieldFor(const QString& serviceId, const QString& section) const
{
    const auto it = m_services.constFind(serviceId);
    if (it == m_services.constEnd()) return QStringLiteral("name");
    const auto field = it->sortFields.value(section);
    return (field == QStringLiteral("modified") || field == QStringLiteral("size") || field == QStringLiteral("type"))
        ? field : QStringLiteral("name");
}

bool WebDavLocalStore::sortAscendingFor(const QString& serviceId, const QString& section) const
{
    const auto it = m_services.constFind(serviceId);
    if (it == m_services.constEnd()) return true;
    return it->sortAscending.value(section, true);
}

void WebDavLocalStore::setSortFor(const QString& serviceId, const QString& section, const QString& field, bool ascending)
{
    load();
    if (serviceId.isEmpty()) return;
    auto& state = m_services[serviceId];
    if (state.sortFields.value(section) == field && state.sortAscending.value(section, true) == ascending) return;
    state.sortFields.insert(section, field);
    state.sortAscending.insert(section, ascending);
    save();
}

void WebDavLocalStore::upsertProgress(const QString& serviceId, const WebDavProgressRecord& record)
{
    load();
    if (serviceId.isEmpty() || record.canonicalUrl.isEmpty()) return;
    auto& state = m_services[serviceId];
    auto updated = record;
    if (updated.updatedAtEpochMs <= 0) {
        updated.updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
    }
    // Preserve prior privacy flag once marked private.
    const auto existing = state.progress.constFind(updated.canonicalUrl);
    if (existing != state.progress.constEnd()) {
        updated.privacyMode = updated.privacyMode || existing->privacyMode;
        if (updated.coverRemoteUrl.isEmpty()) updated.coverRemoteUrl = existing->coverRemoteUrl;
        if (updated.relativePath.isEmpty()) updated.relativePath = existing->relativePath;
        if (updated.title.isEmpty()) updated.title = existing->title;
    }
    state.progress.insert(updated.canonicalUrl, std::move(updated));

    // Bound stored progress records per service by pruning oldest.
    if (state.progress.size() > maxProgressRecordsPerService) {
        std::vector<std::pair<QString, qint64>> ages;
        ages.reserve(static_cast<size_t>(state.progress.size()));
        for (auto it = state.progress.constBegin(); it != state.progress.constEnd(); ++it) {
            ages.emplace_back(it.key(), it.value().updatedAtEpochMs);
        }
        std::ranges::sort(ages, [](const auto& a, const auto& b) { return a.second < b.second; });
        const auto toDrop = static_cast<int>(ages.size()) - maxProgressRecordsPerService;
        for (int i = 0; i < toDrop; ++i) {
            state.progress.remove(ages[static_cast<size_t>(i)].first);
        }
    }
    save();
}

std::optional<WebDavProgressRecord> WebDavLocalStore::progressFor(const QString& serviceId,
                                                                  const QString& canonicalUrl,
                                                                  bool includePrivate) const
{
    const auto it = m_services.constFind(serviceId);
    if (it == m_services.constEnd()) return std::nullopt;
    const auto rec = it->progress.constFind(canonicalUrl);
    if (rec == it->progress.constEnd()) return std::nullopt;
    if (rec->privacyMode && !includePrivate) return std::nullopt;
    return *rec;
}

std::vector<WebDavProgressRecord> WebDavLocalStore::continueWatchingFor(const QString& serviceId,
                                                                        bool includePrivate,
                                                                        int limit) const
{
    std::vector<WebDavProgressRecord> result;
    const auto it = m_services.constFind(serviceId);
    if (it == m_services.constEnd()) return result;
    for (const auto& rec : it->progress) {
        if (rec.privacyMode && !includePrivate) continue;
        if (rec.completed || rec.positionSeconds <= 0) continue;
        result.push_back(rec);
    }
    std::ranges::sort(result, [](const auto& a, const auto& b) {
        return a.updatedAtEpochMs > b.updatedAtEpochMs;
    });
    if (limit > 0 && static_cast<int>(result.size()) > limit) {
        result.resize(static_cast<size_t>(limit));
    }
    return result;
}

void WebDavLocalStore::upsertAudioMeta(const QString& serviceId, const WebDavAudioMetaRecord& record)
{
    load();
    if (serviceId.isEmpty() || record.canonicalUrl.isEmpty()) return;
    auto& state = m_services[serviceId];
    auto updated = record;
    if (updated.updatedAtEpochMs <= 0) {
        updated.updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
    }
    state.audioMeta.insert(updated.canonicalUrl, std::move(updated));
    if (state.audioMeta.size() > maxAudioMetaPerService) {
        std::vector<std::pair<QString, qint64>> ages;
        ages.reserve(static_cast<size_t>(state.audioMeta.size()));
        for (auto it = state.audioMeta.constBegin(); it != state.audioMeta.constEnd(); ++it) {
            ages.emplace_back(it.key(), it.value().updatedAtEpochMs);
        }
        std::ranges::sort(ages, [](const auto& a, const auto& b) { return a.second < b.second; });
        const auto toDrop = static_cast<int>(ages.size()) - maxAudioMetaPerService;
        for (int i = 0; i < toDrop; ++i) {
            state.audioMeta.remove(ages[static_cast<size_t>(i)].first);
        }
    }
    save();
}

std::optional<WebDavAudioMetaRecord> WebDavLocalStore::audioMetaFor(const QString& serviceId,
                                                                    const QString& canonicalUrl) const
{
    const auto it = m_services.constFind(serviceId);
    if (it == m_services.constEnd()) return std::nullopt;
    const auto rec = it->audioMeta.constFind(canonicalUrl);
    if (rec == it->audioMeta.constEnd()) return std::nullopt;
    return *rec;
}

void WebDavLocalStore::upsertMediaMeta(const QString& serviceId, const WebDavMediaMetaRecord& record)
{
    load();
    if (serviceId.isEmpty() || record.canonicalUrl.isEmpty()) return;
    auto updated = record;
    if (updated.updatedAtEpochMs <= 0) updated.updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
    m_services[serviceId].mediaMeta.insert(updated.canonicalUrl, std::move(updated));
    auto& media = m_services[serviceId].mediaMeta;
    if (media.size() > 1000) {
        QString oldestKey;
        qint64 oldest = std::numeric_limits<qint64>::max();
        for (auto it = media.constBegin(); it != media.constEnd(); ++it) {
            if (it->updatedAtEpochMs < oldest) { oldest = it->updatedAtEpochMs; oldestKey = it.key(); }
        }
        if (!oldestKey.isEmpty()) media.remove(oldestKey);
    }
    save();
}

std::optional<WebDavMediaMetaRecord> WebDavLocalStore::mediaMetaFor(const QString& serviceId,
                                                                    const QString& canonicalUrl,
                                                                    const QString& revision) const
{
    const auto it = m_services.constFind(serviceId);
    if (it == m_services.constEnd()) return std::nullopt;
    const auto record = it->mediaMeta.constFind(canonicalUrl);
    if (record == it->mediaMeta.constEnd() || record->revision != revision) return std::nullopt;
    return *record;
}

bool WebDavLocalStore::isFavorite(const QString& serviceId, const QString& canonicalUrl, bool includePrivate) const
{
    const auto it = m_services.constFind(serviceId);
    if (it == m_services.constEnd()) return false;
    const auto fav = it->favorites.constFind(canonicalUrl);
    if (fav == it->favorites.constEnd()) return false;
    if (fav->privacyMode && !includePrivate) return false;
    return true;
}

bool WebDavLocalStore::toggleFavorite(const QString& serviceId, const WebDavShortcutRecord& record)
{
    load();
    if (serviceId.isEmpty() || record.canonicalUrl.isEmpty()) return false;
    auto& state = m_services[serviceId];
    if (state.favorites.contains(record.canonicalUrl)) {
        state.favorites.remove(record.canonicalUrl);
        save();
        return false;
    }
    auto copy = record;
    copy.timestampEpochMs = QDateTime::currentMSecsSinceEpoch();
    state.favorites.insert(copy.canonicalUrl, std::move(copy));
    save();
    return true;
}

void WebDavLocalStore::removeFavorite(const QString& serviceId, const QString& canonicalUrl)
{
    load();
    auto it = m_services.find(serviceId);
    if (it == m_services.end()) return;
    if (it->favorites.remove(canonicalUrl) > 0) {
        save();
    }
}

std::vector<WebDavShortcutRecord> WebDavLocalStore::favoritesFor(const QString& serviceId, bool includePrivate) const
{
    std::vector<WebDavShortcutRecord> result;
    const auto it = m_services.constFind(serviceId);
    if (it == m_services.constEnd()) return result;
    for (const auto& rec : it->favorites) {
        if (rec.privacyMode && !includePrivate) continue;
        result.push_back(rec);
    }
    std::ranges::sort(result, [](const auto& a, const auto& b) {
        return a.timestampEpochMs > b.timestampEpochMs;
    });
    return result;
}

void WebDavLocalStore::recordRecentVisit(const QString& serviceId, const WebDavShortcutRecord& record)
{
    load();
    if (serviceId.isEmpty() || record.canonicalUrl.isEmpty()) return;
    auto& state = m_services[serviceId];
    bool priorPrivate = false;
    auto it = std::ranges::find_if(state.recentVisits, [&](const auto& existing) {
        return existing.canonicalUrl == record.canonicalUrl;
    });
    if (it != state.recentVisits.end()) {
        priorPrivate = it->privacyMode;
        state.recentVisits.erase(it);
    }
    auto copy = record;
    copy.privacyMode = copy.privacyMode || priorPrivate;
    copy.timestampEpochMs = QDateTime::currentMSecsSinceEpoch();
    state.recentVisits.insert(state.recentVisits.begin(), std::move(copy));
    if (static_cast<int>(state.recentVisits.size()) > maxRecentVisitsPerService) {
        state.recentVisits.resize(static_cast<size_t>(maxRecentVisitsPerService));
    }
    save();
}

void WebDavLocalStore::removeRecentVisit(const QString& serviceId, const QString& canonicalUrl)
{
    load();
    auto it = m_services.find(serviceId);
    if (it == m_services.end()) return;
    const auto erased = std::erase_if(it->recentVisits, [&](const auto& existing) {
        return existing.canonicalUrl == canonicalUrl;
    });
    if (erased > 0) {
        save();
    }
}

void WebDavLocalStore::clearRecentVisits(const QString& serviceId, bool includePrivate)
{
    load();
    auto it = m_services.find(serviceId);
    if (it == m_services.end()) return;
    if (includePrivate) {
        if (it->recentVisits.empty()) return;
        it->recentVisits.clear();
    } else {
        const auto erased = std::erase_if(it->recentVisits, [](const auto& existing) {
            return !existing.privacyMode;
        });
        if (erased == 0) return;
    }
    save();
}

std::vector<WebDavShortcutRecord> WebDavLocalStore::recentVisitsFor(const QString& serviceId, bool includePrivate) const
{
    std::vector<WebDavShortcutRecord> result;
    const auto it = m_services.constFind(serviceId);
    if (it == m_services.constEnd()) return result;
    for (const auto& rec : it->recentVisits) {
        if (rec.privacyMode && !includePrivate) continue;
        result.push_back(rec);
    }
    return result;
}

void WebDavLocalStore::clearServiceData(const QString& serviceId)
{
    load();
    if (m_services.remove(serviceId) > 0) {
        save();
    }
}
