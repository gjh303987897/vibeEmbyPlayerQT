#pragma once

#include <QHash>
#include <QJsonObject>
#include <QStringList>

// OpenSubsonic songLyrics v1/v2, normalized to the playback clock.
class NavidromeLyrics {
public:
    static NavidromeLyrics fromResponse(const QJsonObject& response);
    const QStringList& lines() const { return m_lines; }
    bool timed() const { return !m_starts.isEmpty(); }
    int lineAt(double seconds) const;
    double timeAt(int index) const;
    // UTF-16 prefix length, or -1 for a line without word timing.
    int sungLength(int index, double seconds) const;

private:
    struct Cue { qint64 start; int length; };
    QStringList m_lines;
    QList<qint64> m_starts;
    QHash<int, QList<Cue>> m_cues;
};
