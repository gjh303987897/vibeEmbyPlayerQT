#pragma once

#include "models/DailyUsageStat.h"

#include <QDate>
#include <QMap>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <vector>

namespace HistoryInsights {
using Week = std::array<qint64, 7>;
using Hours = std::array<qint64, 24>;

struct Snapshot {
    std::vector<DailyUsageStat> rows;
    QVariantMap summary;
    qint64 watch {}, normalIn {}, normalOut {}, keepAliveIn {}, keepAliveOut {};
};

struct Period {
    qint64 seconds {}, bytes {};
    int days {};

    QVariantMap values(QDate end, int length) const
    {
        return {{"from", end.addDays(1 - length).toString(Qt::ISODate)}, {"through", end.toString(Qt::ISODate)},
                {"watch", seconds}, {"days", days}, {"bytes", bytes}};
    }
};

inline QVariantList historyWeekBars(const Week& recent, QDate today, int retentionDays)
{
    QVariantList week;
    const auto peak = std::max<qint64>(1, std::ranges::max(recent));
    for (int age = static_cast<int>(recent.size()) - 1; age >= 0; --age) {
        const auto value = recent[age];
        week.append(QVariantMap {
            {QStringLiteral("day"), today.addDays(-age).toString(QStringLiteral("M/d"))},
            {QStringLiteral("value"), value},
            {QStringLiteral("retained"), age < retentionDays},
            {QStringLiteral("ratio"), static_cast<double>(value) / peak},
        });
    }
    return week;
}

using Sources = QMap<QString, qint64>;

inline QVariantList sourceShares(const Sources& sources, qint64 total)
{
    QVariantList shares;
    auto keys = sources.keys();
    std::ranges::stable_sort(keys, [&](const auto& a, const auto& b) { return sources.value(a) > sources.value(b); });
    for (const auto& key : keys) {
        shares.append(QVariantMap {{"type", key}, {"seconds", sources.value(key)},
                                   {"ratio", double(sources.value(key)) / total}});
    }
    return shares;
}

inline QVariantMap monthReview(const QMap<QDate, qint64>& daily, QDate today, QDate cutoff)
{
    const auto first = QDate(today.year(), today.month(), 1);
    const auto start = std::max(first, cutoff);
    const auto priorStart = first.addMonths(-1);
    const auto priorEnd = today.addMonths(-1);
    const bool comparable = priorStart >= cutoff;
    qint64 watch = 0, prior = 0;
    int active = 0, streak = 0;
    for (auto day = start; day <= today; day = day.addDays(1)) {
        const auto seconds = daily.value(day);
        watch += seconds;
        if (seconds > 0) ++active;
    }
    for (auto day = today; day >= cutoff && daily.value(day) > 0; day = day.addDays(-1)) ++streak;
    if (comparable) {
        for (auto day = priorStart; day <= priorEnd; day = day.addDays(1)) prior += daily.value(day);
    }
    return {{"month", today.month()}, {"from", start.toString(Qt::ISODate)}, {"through", today.toString(Qt::ISODate)},
            {"watch", watch}, {"active", active}, {"average", active ? watch / active : 0}, {"streak", streak},
            {"partial", start > first}, {"comparable", comparable}, {"prior", prior},
            {"change", prior ? 100.0 * (watch - prior) / prior : 0.0}};
}

struct CalendarDay {
    qint64 seconds {}, bytes {};
    Sources sources;
};

inline QVariantMap calendarWindow(const std::array<CalendarDay, 365>& year, int length, QDate today, QDate cutoff)
{
    const auto first = today.addDays(1 - length);
    const int offset = first.dayOfWeek() % 7;
    const int weeks = (offset + length + 6) / 7;
    QVariantList months;
    Sources sources;
    int active = 0;
    qint64 watch = 0, bytes = 0, peak = 0;
    QDate peakDate;
    for (int i = 0; i < length; ++i) {
        const auto date = first.addDays(i);
        const auto& day = year[year.size() - length + i];
        if (day.seconds > 0) ++active;
        if (day.seconds > 0 && day.seconds >= peak) {
            peak = day.seconds;
            peakDate = date;
        }
        watch += day.seconds;
        bytes += day.bytes;
        for (auto it = day.sources.cbegin(); it != day.sources.cend(); ++it) sources[it.key()] += it.value();
        const int week = (offset + i) / 7;
        if (date.day() == 1 && week < weeks - 1)
            months.append(QVariantMap {{"month", date.month()}, {"week", week}});
    }
    if (months.isEmpty() || months.first().toMap().value("week").toInt() >= 2)
        months.prepend(QVariantMap {{"month", first.month()}, {"week", 0}});
    return {{"weeks", weeks}, {"offset", offset}, {"months", months}, {"active", active},
            {"from", std::max(first, cutoff).toString(Qt::ISODate)}, {"through", today.toString(Qt::ISODate)},
            {"peak", peak}, {"peakDate", peakDate.toString(Qt::ISODate)},
            {"seconds", watch}, {"bytes", bytes}, {"sources", sourceShares(sources, watch)}};
}

inline Snapshot summarize(std::vector<DailyUsageStat> rows, const Hours& hours, QDate today, int retention)
{
    Snapshot result;
    result.rows = std::move(rows);
    QMap<QDate, qint64> daily;
    Sources sources;
    std::array<CalendarDay, 365> year {};
    const auto cutoff = today.addDays(1 - retention);
    Week week {};
    std::array<Period, 2> periods {};
    constexpr int length = 7;
    for (const auto& stat : result.rows) {
        const auto date = QDate::fromString(stat.date, Qt::ISODate);
        const auto age = date.daysTo(today);
        if (!date.isValid() || age < 0 || age >= retention) continue;
        result.normalIn += stat.networkBytesIn;
        result.normalOut += stat.networkBytesOut;
        result.keepAliveIn += stat.keepAliveNetworkBytesIn;
        result.keepAliveOut += stat.keepAliveNetworkBytesOut;
        const auto bytes = stat.networkBytesIn + stat.networkBytesOut + stat.keepAliveNetworkBytesIn + stat.keepAliveNetworkBytesOut;
        if (age < std::ssize(year)) {
            auto& day = year[year.size() - 1 - age];
            day.bytes += bytes;
            if (stat.watchSeconds > 0) {
                day.seconds += stat.watchSeconds;
                day.sources[stat.serviceType] += stat.watchSeconds;
            }
        }
        if (age < 2 * length) {
            auto& period = periods[age / length];
            period.bytes += bytes;
            period.seconds += stat.watchSeconds;
            if (stat.watchSeconds > 0 && !daily.contains(date)) ++period.days;
        }
        if (stat.watchSeconds <= 0) continue;
        daily[date] += stat.watchSeconds;
        sources[stat.serviceType] += stat.watchSeconds;
        result.watch += stat.watchSeconds;
        if (age < std::ssize(week)) week[age] += stat.watchSeconds;
    }

    // Share one chronological set of day details between all four windows.
    QVariantList heat, hourly;
    heat.reserve(year.size());
    auto date = today.addDays(1 - std::ssize(year));
    for (const auto& day : year) {
        const int level = date < cutoff ? -1 : day.seconds == 0 ? 0
            : day.seconds < 30 * 60 ? 1 : day.seconds < 60 * 60 ? 2 : day.seconds < 120 * 60 ? 3 : 4;
        heat.append(QVariantMap {{"date", date.toString(Qt::ISODate)}, {"seconds", day.seconds}, {"level", level},
                                 {"bytes", day.bytes}, {"sources", sourceShares(day.sources, day.seconds)}});
        date = date.addDays(1);
    }
    QVariantMap windows;
    int defaultDays = 365;
    for (const int days : {30, 90, 180, 365}) {
        windows.insert(QString::number(days), calendarWindow(year, days, today, cutoff));
        if (retention <= days) defaultDays = std::min(defaultDays, days);
    }
    const auto high = std::ranges::max(hours);
    qint64 tracked = 0;
    for (auto seconds : hours) {
        tracked += seconds;
        hourly.append(QVariantMap {{"seconds", seconds}, {"ratio", high ? double(seconds) / high : 0.0}});
    }
    result.summary = {{"activeDays", int(daily.size())}, {"average", daily.isEmpty() ? 0 : result.watch / daily.size()},
                      {"week", historyWeekBars(week, today, retention)}, {"heat", heat},
                      {"windows", windows}, {"defaultDays", defaultDays}, {"review", monthReview(daily, today, cutoff)},
                      {"sources", sourceShares(sources, result.watch)}, {"hours", hourly}, {"tracked", tracked},
                      {"peakHour", int(std::ranges::max_element(hours) - hours.begin())},
                      {"current", periods[0].values(today, length)}, {"previous", periods[1].values(today.addDays(-length), length)},
                      {"comparable", retention >= 2 * length}, {"retention", retention}};
    return result;
}
} // namespace HistoryInsights
