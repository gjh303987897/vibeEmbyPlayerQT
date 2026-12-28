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

inline Snapshot summarize(std::vector<DailyUsageStat> rows, const Hours& hours, QDate today, int retention)
{
    Snapshot result;
    result.rows = std::move(rows);
    QMap<QDate, qint64> daily;
    QMap<QString, qint64> sources;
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
        if (age < 2 * length) {
            auto& period = periods[age / length];
            period.bytes += stat.networkBytesIn + stat.networkBytesOut + stat.keepAliveNetworkBytesIn + stat.keepAliveNetworkBytesOut;
            period.seconds += stat.watchSeconds;
            if (stat.watchSeconds > 0 && !daily.contains(date)) ++period.days;
        }
        if (stat.watchSeconds <= 0) continue;
        daily[date] += stat.watchSeconds;
        sources[stat.serviceType] += stat.watchSeconds;
        result.watch += stat.watchSeconds;
        if (age < std::ssize(week)) week[age] += stat.watchSeconds;
    }

    QVariantList heat, shares, hourly;
    // The rolling year always fits in 53 Sunday-first columns. Days before
    // the first date and after today are padding, not days with zero activity.
    constexpr int calendarDays = 365;
    constexpr int weeks = 53;
    const auto first = today.addDays(1 - calendarDays);
    const int offset = first.dayOfWeek() % 7;
    const auto retainedFrom = std::max(first, today.addDays(1 - retention));
    QVariantList months;
    int active = 0;
    for (int i = 0; i < calendarDays; ++i) {
        const auto date = first.addDays(i);
        const auto seconds = daily.value(date);
        if (seconds > 0) ++active;
        const int level = date < retainedFrom ? -1 : seconds == 0 ? 0
            : seconds < 30 * 60 ? 1 : seconds < 60 * 60 ? 2 : seconds < 120 * 60 ? 3 : 4;
        heat.append(QVariantMap {{"date", date.toString(Qt::ISODate)}, {"seconds", seconds}, {"level", level}});
        // Label the column containing the first of the month. Reserve two
        // columns for the final label so it stays inside the calendar.
        const int week = (offset + i) / 7;
        if (date.day() == 1 && week < weeks - 1)
            months.append(QVariantMap {{"month", date.month()}, {"week", week}});
    }
    auto keys = sources.keys();
    std::ranges::stable_sort(keys, [&](const auto& a, const auto& b) { return sources.value(a) > sources.value(b); });
    for (const auto& key : keys) {
        shares.append(QVariantMap {{"type", key}, {"seconds", sources.value(key)},
                                   {"ratio", double(sources.value(key)) / result.watch}});
    }
    const auto high = std::ranges::max(hours);
    qint64 tracked = 0;
    for (auto seconds : hours) {
        tracked += seconds;
        hourly.append(QVariantMap {{"seconds", seconds}, {"ratio", high ? double(seconds) / high : 0.0}});
    }
    result.summary = {{"activeDays", int(daily.size())}, {"average", daily.isEmpty() ? 0 : result.watch / daily.size()},
                      {"week", historyWeekBars(week, today, retention)}, {"heat", heat}, {"weeks", weeks},
                      {"calendarFrom", retainedFrom.toString(Qt::ISODate)}, {"calendarOffset", offset},
                      {"calendarActive", active}, {"months", months},
                      {"sources", shares}, {"hours", hourly}, {"tracked", tracked},
                      {"peakHour", int(std::ranges::max_element(hours) - hours.begin())},
                      {"current", periods[0].values(today, length)}, {"previous", periods[1].values(today.addDays(-length), length)},
                      {"comparable", retention >= 2 * length}, {"retention", retention}};
    return result;
}
} // namespace HistoryInsights
