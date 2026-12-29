#include "database/SessionRepository.h"
#include "viewmodels/PlaybackHistoryListModel.h"
#include "TimeFixtures.h"
#include "viewmodels/HistoryInsights.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSettings>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

using namespace TimeFixtures;

class PlaybackHistoryTest final : public QObject {
    Q_OBJECT
    QTemporaryDir m_settingsDirectory;
    QSettings::Format m_originalFormat {QSettings::defaultFormat()};

private slots:
    void initTestCase()
    {
        QVERIFY(m_settingsDirectory.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
    }
    void cleanupTestCase() { QSettings::setDefaultFormat(m_originalFormat); }
    void persistsFiltersUpdatesAndDeletesRecords();
    void supportsDateManagement();
    void filtersAndUsageBuckets();
    void viewingCalendar();
    void monthReviewAndWindows();
    void batchSelectionAndAtomicRemoval();
    void configuresHistoryRetentionAndPrunesExpiredRecords();
    void keepsSameTargetFromDifferentServices();
    void migratesExistingLinkHistory();
    void deduplicatesExistingGlobalHistory();
    void usesManagedPathForIptvServiceCards();
    void persistsAndClearsEmbyRecommendationCache();
};

namespace {
QString uniqueConnectionName()
{
    return QStringLiteral("playback-history-test-%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
}

PlaybackHistoryItem historyItem(const QString& id,
                                PlaybackHistorySource source,
                                const QString& target,
                                const QString& timestamp,
                                bool privacyMode = false)
{
    const auto playedAt = QDateTime::fromString(timestamp, Qt::ISODate);
    return PlaybackHistoryItem {
        .id = id,
        .source = source,
        .serviceId = source == PlaybackHistorySource::Local ? QString {} : QStringLiteral("service-1"),
        .serviceName = source == PlaybackHistorySource::Local ? QStringLiteral("Local Playback") : QStringLiteral("Server One"),
        .replayTarget = target,
        .title = id,
        .subtitle = QStringLiteral("subtitle"),
        .playedDate = playedAt.toLocalTime().date(),
        .playedAt = playedAt,
        .updatedAt = playedAt,
        .privacyMode = privacyMode,
    };
}
}

void PlaybackHistoryTest::persistsFiltersUpdatesAndDeletesRecords()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SessionRepository repository(uniqueConnectionName(), directory.filePath(QStringLiteral("history.sqlite3")));
    QVERIFY(repository.initialize().has_value());

    const auto older = historyItem(QStringLiteral("older"),
                                   PlaybackHistorySource::Local,
                                   QStringLiteral("C:/Media/older.mkv"),
                                   stampAt(2, 8, 0));
    const auto newer = historyItem(QStringLiteral("newer"),
                                   PlaybackHistorySource::Emby,
                                   QStringLiteral("item-42"),
                                   stampAt(1, 9, 30));
    const auto privateItem = historyItem(QStringLiteral("private"),
                                         PlaybackHistorySource::Link,
                                         QStringLiteral("https://example.com/private.m3u8"),
                                         stampAt(0, 10, 0),
                                         true);
    const auto latestSameItem = historyItem(QStringLiteral("latest-same-item"),
                                            PlaybackHistorySource::Emby,
                                            QStringLiteral("item-42"),
                                            stampAt(1, 11, 0));
    QVERIFY(repository.savePlaybackHistory(older).has_value());
    QVERIFY(repository.savePlaybackHistory(newer).has_value());
    QVERIFY(repository.savePlaybackHistory(latestSameItem).has_value());
    QVERIFY(repository.savePlaybackHistory(privateItem).has_value());

    const auto normalItems = repository.loadPlaybackHistory(false, 0, 20);
    QVERIFY(normalItems.has_value());
    QCOMPARE(normalItems->size(), size_t { 2 });
    QCOMPARE(normalItems->front().id, QStringLiteral("latest-same-item"));

    const auto allItems = repository.loadPlaybackHistory(true, 0, 20);
    QVERIFY(allItems.has_value());
    QCOMPARE(allItems->size(), size_t { 3 });
    QCOMPARE(allItems->front().id, QStringLiteral("private"));

    const auto localItems = repository.loadPlaybackHistory(true, 0, 20, PlaybackHistorySource::Local);
    QVERIFY(localItems.has_value());
    QCOMPARE(localItems->size(), size_t { 1 });
    QCOMPARE(localItems->front().id, QStringLiteral("older"));

    const auto firstPage = repository.loadPlaybackHistory(true, 0, 1);
    const auto secondPage = repository.loadPlaybackHistory(true, 1, 1);
    QVERIFY(firstPage.has_value());
    QVERIFY(secondPage.has_value());
    QCOMPARE(firstPage->size(), size_t { 1 });
    QCOMPARE(secondPage->size(), size_t { 1 });
    QCOMPARE(firstPage->front().id, QStringLiteral("private"));
    QCOMPARE(secondPage->front().id, QStringLiteral("latest-same-item"));

    QVERIFY(repository.updatePlaybackHistoryProgress(QStringLiteral("latest-same-item"),
                                                     315,
                                                     600,
                                                     true,
                                                     playedAt(1, 11, 6))
                .has_value());
    const auto updated = repository.loadPlaybackHistory(true, 0, 20, PlaybackHistorySource::Emby);
    QVERIFY(updated.has_value());
    QCOMPARE(updated->front().positionSeconds, qint64 { 315 });
    QCOMPARE(updated->front().durationSeconds, qint64 { 600 });
    QVERIFY(updated->front().completed);

    const auto summary = repository.loadPlaybackHistoryBreakdown(false, PlaybackHistorySource::Emby);
    QVERIFY(summary);
    QCOMPARE(summary->size(), size_t { 1 });
    QCOMPARE(summary->front().date, dayAt(1));
    QCOMPARE(summary->front().records, 1);
    QCOMPARE(summary->front().completed, 1);
    QCOMPARE(summary->front().inProgress, 0);
    const auto normalDays = repository.loadPlaybackHistoryBreakdown(false);
    const auto allDays = repository.loadPlaybackHistoryBreakdown(true);
    QVERIFY(normalDays && allDays);
    QCOMPARE(normalDays->size(), size_t { 2 });
    QCOMPARE(allDays->size(), size_t { 3 });

    PlaybackHistoryListModel model;
    model.setItems(*allItems);
    QCOMPARE(model.count(), 3);
    QVERIFY(model.itemById(QStringLiteral("latest-same-item")) != nullptr);

    QVERIFY(repository.deletePlaybackHistory(QStringLiteral("latest-same-item")).has_value());
    const auto afterDelete = repository.loadPlaybackHistory(true, 0, 20);
    QVERIFY(afterDelete.has_value());
    QCOMPARE(afterDelete->size(), size_t { 2 });
}

void PlaybackHistoryTest::keepsSameTargetFromDifferentServices()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    SessionRepository repository(uniqueConnectionName(), directory.filePath(QStringLiteral("history.sqlite3")));
    QVERIFY(repository.initialize().has_value());

    PlaybackHistoryItem first = historyItem(
        QStringLiteral("first-service"),
        PlaybackHistorySource::Emby,
        QStringLiteral("item-42"),
        stampAt(1, 10, 0));
    first.serviceId = QStringLiteral("emby-service-1");
    first.serviceName = QStringLiteral("Emby One");
    first.title = QStringLiteral("Shared Movie");

    PlaybackHistoryItem second = first;
    second.id = QStringLiteral("second-service");
    second.serviceId = QStringLiteral("emby-service-2");
    second.serviceName = QStringLiteral("Emby Two");
    second.playedAt = playedAt(1, 11, 0);

    QVERIFY(repository.savePlaybackHistory(first).has_value());
    QVERIFY(repository.savePlaybackHistory(second).has_value());

    const auto loaded = repository.loadPlaybackHistory(false, 0, 20);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->size(), size_t { 2 });
    QCOMPARE(loaded->at(0).id, QStringLiteral("second-service"));
    QCOMPARE(loaded->at(1).id, QStringLiteral("first-service"));
}

void PlaybackHistoryTest::batchSelectionAndAtomicRemoval()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto connection = uniqueConnectionName();
    SessionRepository repository(connection, directory.filePath("batch.db"));
    QVERIFY(repository.initialize());
    const auto local = historyItem("local", PlaybackHistorySource::Local, "sample.mp4", stampAt(0, 10));
    const auto link = historyItem("link", PlaybackHistorySource::Link, "https://example.org/sample.mp4", stampAt(0, 11));
    const auto hidden = historyItem("hidden", PlaybackHistorySource::Link, "https://example.org/private", stampAt(0, 12), true);
    for (const auto& item : {local, link, hidden}) QVERIFY(repository.savePlaybackHistory(item));
    for (const auto& item : {link, hidden}) {
        QVERIFY(repository.saveLinkPlaybackHistory({
            .id = item.id, .playbackUrl = QUrl(item.replayTarget), .playedDate = item.playedDate,
            .playedAt = item.playedAt, .privacyMode = item.privacyMode,
        }));
    }
    PlaybackHistoryListModel model;
    model.setItems({local});
    model.toggleSelection(0);
    model.appendItems({link});
    QCOMPARE(model.selectedCount(), 1);
    QVERIFY(model.data(model.index(0), PlaybackHistoryListModel::MarkedRole).toBool());
    model.selectLoaded(true);
    QCOMPARE(model.selectedCount(), 2);
    model.setItems({link});
    QCOMPARE(model.selectedCount(), 0);

    QSqlQuery query(QSqlDatabase::database(connection));
    QVERIFY(query.exec("CREATE TRIGGER reject_link BEFORE DELETE ON link_playback_history "
                       "BEGIN SELECT RAISE(ABORT, 'fixture'); END"));
    const QSet<QString> ids {local.id, link.id, hidden.id, "missing"};
    QVERIFY(!repository.deletePlaybackHistoryBatch(ids, false, PlaybackHistorySource::Unknown));
    const auto unchanged = repository.loadPlaybackHistory(true, 0, 10);
    QVERIFY(unchanged);
    QCOMPARE(unchanged->size(), size_t {3});
    QVERIFY(query.exec("DROP TRIGGER reject_link"));
    const auto removed = repository.deletePlaybackHistoryBatch(ids, false, PlaybackHistorySource::Link);
    QVERIFY(removed);
    QCOMPARE(*removed, 1);
    const auto links = repository.loadLinkPlaybackHistory(true);
    QVERIFY(links);
    QCOMPARE(links->size(), size_t {1});
    QCOMPARE(links->front().id, hidden.id);
    const auto remaining = repository.loadPlaybackHistory(true, 0, 10);
    QVERIFY(remaining);
    QCOMPARE(remaining->size(), size_t {2});
    QCOMPARE(remaining->back().id, local.id);
}

void PlaybackHistoryTest::viewingCalendar()
{
    // Exercise all seven alignments, including a leap day and month boundary.
    for (int i = 0; i < 7; ++i) {
        const auto today = QDate(2024, 3, 1).addDays(i);
        std::vector<DailyUsageStat> rows;
        const std::array<qint64, 6> samples {0, 1, 1799, 1800, 3600, 7200};
        for (int j = 0; j < std::ssize(samples); ++j) {
            rows.push_back({.date = today.addDays(j - 5).toString(Qt::ISODate), .serviceType = "Local",
                            .watchSeconds = samples[j]});
        }
        rows.push_back({.date = today.addDays(-365).toString(Qt::ISODate), .serviceType = "Local", .watchSeconds = 60});
        const auto summary = HistoryInsights::summarize(rows, {}, today, 730).summary;
        const auto days = summary.value("heat").toList();
        const auto window = summary.value("windows").toMap().value("365").toMap();
        const auto offset = window.value("offset").toInt();
        QCOMPARE(window.value("weeks").toInt(), 53);
        QCOMPARE(days.size(), 365);
        QCOMPARE(window.value("active").toInt(), 5);
        QCOMPARE(summary.value("activeDays").toInt(), 6);
        QCOMPARE(offset, today.dayOfWeek() % 7);
        QCOMPARE(days.front().toMap().value("date").toString(), today.addDays(-364).toString(Qt::ISODate));
        const std::array expected {0, 1, 1, 2, 3, 4};
        for (int j = 0; j < std::ssize(expected); ++j)
            QCOMPARE(days.at(359 + j).toMap().value("level").toInt(), expected[j]);
        const auto months = window.value("months").toList();
        QVERIFY(months.size() >= 11);
        for (const auto& label : months) {
            const auto week = label.toMap().value("week").toInt();
            const auto start = today.addDays(-364 - offset + week * 7);
            const auto first = start.day() == 1 ? start : QDate(start.year(), start.month(), 1).addMonths(1);
            if (!week && first > start.addDays(6)) continue; // label for a partial month
            QVERIFY(start.daysTo(first) < 7);
            QCOMPARE(label.toMap().value("month").toInt(), first.month());
        }
    }
}

void PlaybackHistoryTest::monthReviewAndWindows()
{
    const QDate today(2024, 3, 31);
    std::vector<DailyUsageStat> rows;
    const auto add = [&](QDate day, QString source, qint64 seconds) {
        rows.push_back({.date = day.toString(Qt::ISODate), .serviceType = source,
                        .watchSeconds = seconds, .networkBytesIn = 24, .keepAliveNetworkBytesOut = 5});
    };
    add(today, "Local", 1500);
    add(today, "WebDAV", 900);
    add(today.addDays(-1), "WebDAV", 600);
    add(today.addDays(-2), "WebDAV", 0);
    add(QDate(2024, 3, 1), "Local", 600);
    add(QDate(2024, 2, 29), "WebDAV", 1800);
    const auto summary = HistoryInsights::summarize(rows, {}, today, 180).summary;
    const auto review = summary.value("review").toMap();
    QCOMPARE(review.value("watch").toLongLong(), 3600);
    QCOMPARE(review.value("average").toLongLong(), 1200);
    QCOMPARE(review.value("active").toInt(), 3);
    QCOMPARE(review.value("streak").toInt(), 2);
    QVERIFY(review.value("comparable").toBool());
    QCOMPARE(review.value("change").toDouble(), 100.0);
    QCOMPARE(summary.value("defaultDays").toInt(), 180);
    const auto windows = summary.value("windows").toMap();
    for (const int days : {30, 90, 180, 365}) {
        const auto window = windows.value(QString::number(days)).toMap();
        const auto offset = today.addDays(1 - days).dayOfWeek() % 7;
        QCOMPARE(window.value("offset").toInt(), offset);
        QCOMPARE(window.value("weeks").toInt(), (offset + days + 6) / 7);
        QCOMPARE(window.value("seconds").toLongLong(), days == 30 ? 3000 : 5400);
    }
    const auto day = summary.value("heat").toList().last().toMap();
    QCOMPARE(day.value("sources").toList().size(), 2);
    QCOMPARE(day.value("bytes").toLongLong(), 58);
    const auto limited = HistoryInsights::summarize(rows, {}, today, 1).summary;
    const auto partial = limited.value("review").toMap();
    QCOMPARE(limited.value("defaultDays").toInt(), 30);
    QVERIFY(partial.value("partial").toBool());
    QVERIFY(!partial.value("comparable").toBool());
    QCOMPARE(partial.value("watch").toLongLong(), 2400);
    QCOMPARE(partial.value("streak").toInt(), 1);
    const auto empty = HistoryInsights::summarize({}, {}, today, 365).summary.value("review").toMap();
    QCOMPARE(empty.value("average").toLongLong(), 0);
    QCOMPARE(empty.value("change").toDouble(), 0.0);
}

void PlaybackHistoryTest::filtersAndUsageBuckets()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SessionRepository repository(uniqueConnectionName(), directory.filePath("usage.sqlite3"));
    QVERIFY(repository.initialize());
    repository.setHistoryRetentionDays(30);
    using Source = PlaybackHistorySource;
    using Status = PlaybackHistoryFilter::Status;
    auto item = historyItem("started", Source::Local, "/a.mp4", stampAt(1, 10));
    QVERIFY(repository.savePlaybackHistory(item));
    item = historyItem("progress", Source::Local, "/b.mp4", stampAt(1, 11));
    item.positionSeconds = 50;
    QVERIFY(repository.savePlaybackHistory(item));
    item = historyItem("today", Source::Local, "/c.mp4", stampAt(0, 11));
    item.positionSeconds = 50;
    QVERIFY(repository.savePlaybackHistory(item));
    PlaybackHistoryFilter filter {Status::NoProgress, dayAt(1), dayAt(1)};
    auto page = repository.loadPlaybackHistory(false, 0, 10, Source::Local, filter);
    QVERIFY(page && page->size() == 1);
    QCOMPARE(page->front().id, "started");
    filter.status = Status::InProgress;
    const auto deleted = repository.deletePlaybackHistoryBatch({"started", "progress", "today"}, false, Source::Local, filter);
    QVERIFY(deleted && *deleted == 1);
    auto remaining = repository.loadPlaybackHistory(false, 0, 10);
    QVERIFY(remaining && remaining->size() == 2);

    const ServerConfig source {.id = "one", .name = "One", .serviceType = ServiceType::WebDAV};
    const auto start = QDateTime(dayAt(1), QTime(23, 59, 50));
    forEachUsageHour(start.toUTC(), 25, [&](QDateTime bucket, qint64 seconds) {
        QVERIFY(repository.addDailyUsage(source, false, seconds, 0, 0, 0, 0, bucket));
    });
    QVERIFY(repository.addDailyUsage(source, true, 120, 0, 0, 0, 0, start));
    QVERIFY(repository.addDailyUsage(source, false, 90, 42, 0, 0, 0, start.addDays(-7)));
    const auto hours = repository.loadHourlyWatchStats(false);
    QVERIFY(hours);
    QCOMPARE(hours->at(23), 100);
    QCOMPARE(hours->at(0), 15);
    const auto all = repository.loadHourlyWatchStats(true);
    QVERIFY(all && all->at(23) == 220);
    const auto rows = repository.loadDailyUsageStats(false);
    QVERIFY(rows && rows->size() == 3);
    const auto insights = HistoryInsights::summarize(*rows, *hours, dayAt(0), 30);
    QCOMPARE(insights.watch, 115);
    QCOMPARE(insights.summary.value("current").toMap().value("days").toInt(), 2);
    QCOMPARE(insights.summary.value("previous").toMap().value("watch").toLongLong(), 90);
    QCOMPARE(insights.summary.value("previous").toMap().value("bytes").toLongLong(), 42);
    QCOMPARE(insights.summary.value("peakHour").toInt(), 23);
    repository.setHistoryRetentionDays(1);
    QVERIFY(repository.pruneOldHistory());
    repository.setHistoryRetentionDays(30);
    const auto pruned = repository.loadHourlyWatchStats(true);
    QVERIFY(pruned && pruned->at(23) == 0 && pruned->at(0) == 15);
}

void PlaybackHistoryTest::supportsDateManagement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SessionRepository repository(uniqueConnectionName(), directory.filePath(QStringLiteral("date-management.sqlite3")));
    QVERIFY(repository.initialize().has_value());

    const auto firstDay = historyItem(QStringLiteral("first-day"),
                                      PlaybackHistorySource::Local,
                                      QStringLiteral("C:/Media/first-day.mkv"),
                                      stampAt(1, 8, 0));
    const auto firstDayPrivate = historyItem(QStringLiteral("first-day-private"),
                                             PlaybackHistorySource::Link,
                                             QStringLiteral("https://example.com/private.m3u8"),
                                             stampAt(1, 9, 0),
                                             true);
    const auto secondDay = historyItem(QStringLiteral("second-day"),
                                       PlaybackHistorySource::Local,
                                       QStringLiteral("C:/Media/second-day.mkv"),
                                       stampAt(0, 8, 0));
    QVERIFY(repository.savePlaybackHistory(firstDay).has_value());
    QVERIFY(repository.savePlaybackHistory(firstDayPrivate).has_value());
    QVERIFY(repository.savePlaybackHistory(secondDay).has_value());

    const auto dates = repository.loadPlaybackHistoryDates(false);
    QVERIFY(dates.has_value());
    QCOMPARE(dates->size(), 2);
    QVERIFY(dates->contains(firstDay.playedDate.toString(Qt::ISODate)));
    QVERIFY(dates->contains(secondDay.playedDate.toString(Qt::ISODate)));

    const auto normalDay = repository.loadPlaybackHistoryForDate(false, firstDay.playedDate);
    QVERIFY(normalDay.has_value());
    QCOMPARE(normalDay->size(), size_t { 1 });
    QCOMPARE(normalDay->front().id, firstDay.id);

    QVERIFY(repository.deletePlaybackHistoryForDate(false, firstDay.playedDate).has_value());
    const auto afterNormalDelete = repository.loadPlaybackHistoryForDate(true, firstDay.playedDate);
    QVERIFY(afterNormalDelete.has_value());
    QCOMPARE(afterNormalDelete->size(), size_t { 1 });
    QCOMPARE(afterNormalDelete->front().id, firstDayPrivate.id);

    QVERIFY(repository.deletePlaybackHistoryForDate(true, firstDay.playedDate).has_value());
    const auto afterAllDelete = repository.loadPlaybackHistoryForDate(true, firstDay.playedDate);
    QVERIFY(afterAllDelete.has_value());
    QVERIFY(afterAllDelete->empty());
}

void PlaybackHistoryTest::configuresHistoryRetentionAndPrunesExpiredRecords()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto connection = uniqueConnectionName();
    SessionRepository repository(connection, directory.filePath(QStringLiteral("retention.sqlite3")));
    QVERIFY(repository.initialize().has_value());

    const auto previousRetention = repository.historyRetentionDays();
    repository.setHistoryRetentionDays(2);
    QCOMPARE(repository.historyRetentionDays(), 2);

    const auto expired = historyItem(QStringLiteral("expired"),
                                     PlaybackHistorySource::Local,
                                     QStringLiteral("C:/Media/expired.mkv"),
                                     stampAt(2, 23, 59), true);
    const auto retained = historyItem(QStringLiteral("retained"),
                                      PlaybackHistorySource::Local,
                                      QStringLiteral("C:/Media/retained.mkv"),
                                      stampAt(1, 0, 0));
    QVERIFY(repository.savePlaybackHistory(expired).has_value());
    QVERIFY(repository.savePlaybackHistory(retained).has_value());

    LinkPlaybackHistoryItem expiredLink {
        .id = QStringLiteral("expired-link"),
        .playbackUrl = QUrl(QStringLiteral("https://example.com/expired.m3u8")),
        .playedDate = expired.playedDate,
        .playedAt = expired.playedAt,
        .privacyMode = false,
    };
    QVERIFY(repository.saveLinkPlaybackHistory(expiredLink).has_value());

    {
        QSqlQuery usage(QSqlDatabase::database(connection));
        usage.prepare(QStringLiteral(
            "INSERT INTO daily_usage_stats (stat_date, service_id, service_name, service_type, watch_seconds, updated_at) "
            "VALUES (:date, 'service-1', 'Server One', 'WebDAV', 60, :updated)"));
        usage.bindValue(QStringLiteral(":date"), dateAt(2));
        usage.bindValue(QStringLiteral(":updated"), stampAt(2, 10));
        QVERIFY(usage.exec());
    }
    const auto days = repository.loadPlaybackHistoryBreakdown(true);
    QVERIFY(days);
    QCOMPARE(days->size(), size_t { 1 });
    QCOMPARE(days->front().date, dayAt(1));
    QVERIFY(repository.pruneOldHistory().has_value());
    // Widen the read window again so the cutoff cannot mask a failed DELETE.
    repository.setHistoryRetentionDays(previousRetention);
    const auto loaded = repository.loadPlaybackHistory(true, 0, 20);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->size(), size_t { 1 });
    QCOMPARE(loaded->front().id, retained.id);
    const auto loadedLinks = repository.loadLinkPlaybackHistory(true);
    QVERIFY(loadedLinks.has_value());
    QVERIFY(loadedLinks->empty());
    const auto stats = repository.loadDailyUsageStats(true);
    QVERIFY(stats);
    QVERIFY(stats->empty());
}

void PlaybackHistoryTest::usesManagedPathForIptvServiceCards()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    SessionRepository repository(uniqueConnectionName(), directory.filePath(QStringLiteral("history.sqlite3")));
    QVERIFY(repository.initialize().has_value());

    ServerConfig server {
        .id = QStringLiteral("iptv-service"),
        .name = QStringLiteral("Managed IPTV"),
        .baseUrl = QStringLiteral("D:/external/channels.m3u8"),
        .serviceType = ServiceType::IPTV,
    };
    const auto managedPath = directory.filePath(QStringLiteral("app-data/iptv/channels.m3u8"));
    IptvPlaylist playlist {
        .id = QStringLiteral("iptv-playlist-iptv-service"),
        .serviceId = server.id,
        .name = server.name,
        .sourceType = QStringLiteral("LocalFile"),
        .sourcePath = server.baseUrl,
        .importedPath = managedPath,
        .importedAt = QStringLiteral("2026-08-16T00:00:00Z"),
    };
    IptvChannel channel {
        .id = QStringLiteral("channel-one"),
        .playlistId = playlist.id,
        .name = QStringLiteral("Channel One"),
        .groupName = QStringLiteral("Default"),
        .logoUrl = QStringLiteral(""),
        .streamUrl = QStringLiteral("https://example.com/live.m3u8"),
    };

    const auto saveResult = repository.saveIptvPlaylist(server, playlist, { channel });
    if (!saveResult) {
        QFAIL(qPrintable(saveResult.error()));
    }
    const auto cards = repository.loadAllServiceCards();
    QVERIFY(cards.has_value());
    QCOMPARE(cards->size(), size_t { 1 });
    QCOMPARE(cards->front().server.baseUrl, managedPath);
}

void PlaybackHistoryTest::persistsAndClearsEmbyRecommendationCache()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    SessionRepository repository(uniqueConnectionName(), directory.filePath(QStringLiteral("recommendations.sqlite3")));
    QVERIFY(repository.initialize().has_value());
    ServerConfig server {
        .id = QStringLiteral("emby-service"),
        .name = QStringLiteral("Emby"),
        .baseUrl = QStringLiteral("https://emby.example"),
        .serviceType = ServiceType::Emby,
    };
    QVERIFY(repository.saveServer(server).has_value());

    const QByteArray payload = R"([{"id":"series-1"}])";
    const auto refreshedAt = QDateTime::fromString(QStringLiteral("2026-08-18T01:02:03.456Z"), Qt::ISODateWithMs);
    QVERIFY(repository.saveEmbyRecommendationCache(server.id,
                                                   QStringLiteral("user-1"),
                                                   payload,
                                                   refreshedAt)
                .has_value());

    const auto loaded = repository.loadEmbyRecommendationCache(server.id, QStringLiteral("user-1"));
    QVERIFY(loaded.has_value());
    QVERIFY(loaded->has_value());
    QCOMPARE((*loaded)->payload, payload);
    QCOMPARE((*loaded)->refreshedAt.toUTC(), refreshedAt);

    QVERIFY(repository.clearEmbyRecommendationCaches().has_value());
    const auto cleared = repository.loadEmbyRecommendationCache(server.id, QStringLiteral("user-1"));
    QVERIFY(cleared.has_value());
    QVERIFY(!cleared->has_value());
}

void PlaybackHistoryTest::migratesExistingLinkHistory()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto databasePath = directory.filePath(QStringLiteral("migration.sqlite3"));
    const auto olderPlayedAt = playedAt(2, 9, 30);
    const auto latestPlayedAt = playedAt(1, 9, 30);

    {
        const auto connectionName = uniqueConnectionName();
        {
            auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
            database.setDatabaseName(databasePath);
            QVERIFY(database.open());
            QSqlQuery query(database);
            QVERIFY(query.exec(QStringLiteral(
                "CREATE TABLE link_playback_history ("
                "id TEXT PRIMARY KEY, playback_url TEXT NOT NULL, played_date TEXT NOT NULL, played_at TEXT NOT NULL)")));
            query.prepare(QStringLiteral(
                "INSERT INTO link_playback_history (id, playback_url, played_date, played_at) "
                "VALUES (:id, :url, :date, :timestamp)"));
            const auto insertLink = [&](const QString& id, const QDateTime& playedAt) {
                query.bindValue(QStringLiteral(":id"), id);
                query.bindValue(QStringLiteral(":url"),
                                QStringLiteral("https://media.example.com/movie.mp4?token=abc%2F123"));
                query.bindValue(QStringLiteral(":date"), playedAt.toLocalTime().date().toString(Qt::ISODate));
                query.bindValue(QStringLiteral(":timestamp"), playedAt.toUTC().toString(Qt::ISODateWithMs));
                return query.exec();
            };
            QVERIFY(insertLink(QStringLiteral("legacy-link-older"), olderPlayedAt));
            QVERIFY(insertLink(QStringLiteral("legacy-link-latest"), latestPlayedAt));
            database.close();
        }
        QSqlDatabase::removeDatabase(connectionName);
    }

    SessionRepository migratedRepository(uniqueConnectionName(), databasePath);
    QVERIFY(migratedRepository.initialize().has_value());
    const auto items = migratedRepository.loadPlaybackHistory(false, 0, 20, PlaybackHistorySource::Link);
    QVERIFY(items.has_value());
    QCOMPARE(items->size(), size_t { 1 });
    QCOMPARE(items->front().id, QStringLiteral("legacy-link-latest"));
    QCOMPARE(items->front().replayTarget,
             QStringLiteral("https://media.example.com/movie.mp4?token=abc%2F123"));

    QVERIFY(migratedRepository.deletePlaybackHistory(QStringLiteral("legacy-link-latest")).has_value());
    const auto linkItems = migratedRepository.loadLinkPlaybackHistory();
    QVERIFY(linkItems.has_value());
    QVERIFY(linkItems->empty());
}

void PlaybackHistoryTest::deduplicatesExistingGlobalHistory()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto databasePath = directory.filePath(QStringLiteral("existing-duplicates.sqlite3"));
    const auto connectionName = uniqueConnectionName();

    {
        auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(databasePath);
        QVERIFY(database.open());
        QSqlQuery query(database);
        QVERIFY(query.exec(QStringLiteral(
            "CREATE TABLE playback_history ("
            "id TEXT PRIMARY KEY, source_type TEXT NOT NULL, service_id TEXT NOT NULL DEFAULT '', "
            "service_name TEXT NOT NULL DEFAULT '', replay_target TEXT NOT NULL, title TEXT NOT NULL, "
            "subtitle TEXT NOT NULL DEFAULT '', played_date TEXT NOT NULL, played_at TEXT NOT NULL, "
            "updated_at TEXT NOT NULL, position_seconds INTEGER NOT NULL DEFAULT 0, "
            "duration_seconds INTEGER NOT NULL DEFAULT 0, completed INTEGER NOT NULL DEFAULT 0, "
            "privacy_mode INTEGER NOT NULL DEFAULT 0)")));
        QVERIFY(query.exec(QStringLiteral(
            "INSERT INTO playback_history VALUES "
            "('duplicate-older', 'Emby', 'service-1', 'Server One', 'item-42', 'Older title', '', "
            "'%1', '%2', '%2', 120, 600, 0, 0), "
            "('duplicate-latest', 'Emby', 'service-1', 'Server One', 'item-42', 'Latest title', '', "
            "'%3', '%4', '%4', 240, 600, 0, 0)")
            .arg(dateAt(2), stampWithMsAt(2, 8, 0), dateAt(1), stampWithMsAt(1, 8, 0))));
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    SessionRepository repository(uniqueConnectionName(), databasePath);
    QVERIFY(repository.initialize().has_value());
    const auto items = repository.loadPlaybackHistory(true, 0, 20, PlaybackHistorySource::Emby);
    QVERIFY(items.has_value());
    QCOMPARE(items->size(), size_t { 1 });
    QCOMPARE(items->front().id, QStringLiteral("duplicate-latest"));
    QCOMPARE(items->front().title, QStringLiteral("Latest title"));
}

QTEST_GUILESS_MAIN(PlaybackHistoryTest)
#include "PlaybackHistoryTest.moc"
