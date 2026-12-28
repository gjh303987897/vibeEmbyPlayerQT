#pragma once

#include <QDateTime>
#include <algorithm>
#include <QString>
#include <QtGlobal>

struct DailyUsageStat {
    QString date;
    QString serviceId;
    QString serviceName;
    QString serviceType;
    qint64 watchSeconds { 0 };
    qint64 networkBytesIn { 0 };
    qint64 networkBytesOut { 0 };
    qint64 keepAliveNetworkBytesIn { 0 };
    qint64 keepAliveNetworkBytesOut { 0 };
    bool privacyMode { false };
};

enum class NetworkTrafficCategory {
    Normal,
    KeepAlive,
};

// Advance in elapsed seconds so the repeated hour on a DST change is counted twice.
template<class Callback>
void forEachUsageHour(QDateTime start, qint64 seconds, Callback visit)
{
    while (seconds > 0) {
        const auto local = start.toLocalTime();
        const auto time = local.time();
        const auto part = std::min<qint64>(seconds, 3600 - time.minute() * 60 - time.second());
        visit(local, part);
        start = start.addSecs(part);
        seconds -= part;
    }
}
