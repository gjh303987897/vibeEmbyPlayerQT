#include "NavidromeLyrics.h"

#include <QJsonArray>
#include <QStringTokenizer>
#include <algorithm>
#include <cmath>

namespace {
constexpr int maxLines = 4096;
constexpr int maxLineLength = 2048;

qint64 timeMs(const QJsonObject& obj, qint64 offset)
{
    const int start = obj.value("start").toInt(-1);
    return start < 0 ? -1 : std::max<qint64>(0, start - offset);
}
}

NavidromeLyrics NavidromeLyrics::fromResponse(const QJsonObject& response)
{
    NavidromeLyrics fallback;
    const auto tracks = response.value("lyricsList").toObject().value("structuredLyrics").toArray();
    for (const auto& entry : tracks) {
        const auto track = entry.toObject();
        if (track.value("kind").toString("main") != "main") continue;
        const auto rows = track.value("line").toArray();
        if (rows.isEmpty() || rows.size() > maxLines) continue;
        const auto offset = track.value("offset").toInt();
        NavidromeLyrics result;
        QList<int> indices;
        bool synced = track.value("synced").toBool();
        bool hasText = false;
        for (const auto& row : rows) {
            if (result.m_lines.size() == maxLines) break;
            const auto obj = row.toObject();
            const auto value = obj.value("value").toString();
            // Unsynced tags may contain an entire song in one multi-line value.
            if (!synced && value.contains('\n')) {
                for (const auto line : QStringTokenizer{value, QChar('\n')}) {
                    if (result.m_lines.size() == maxLines) break;
                    const auto text = line.left(maxLineLength).trimmed();
                    hasText |= !text.isEmpty();
                    result.m_lines.append(text.toString());
                }
                continue;
            }
            const auto text = value.left(maxLineLength);
            const auto start = timeMs(obj, offset);
            hasText |= !text.trimmed().isEmpty();
            if (start < 0 || (!result.m_starts.isEmpty() && start < result.m_starts.last())) synced = false;
            // Preserve simultaneous lines (e.g. bilingual LRC) as a single seek target.
            if (synced && !result.m_starts.isEmpty() && result.m_starts.last() == start
                && result.m_lines.last().size() + text.size() < maxLineLength) {
                result.m_lines.last().append('\n').append(text);
            } else {
                result.m_starts.append(start);
                result.m_lines.append(text);
            }
            indices.append(int(result.m_lines.size()) - 1);
        }
        if (!hasText) continue;
        if (!synced) {
            result.m_starts.clear();
            if (fallback.m_lines.isEmpty()) fallback = std::move(result);
            continue;
        }

        // A cueLine can describe just one voice. Only light up words if the
        // supplied UTF-8 byte ranges really address our displayed line.
        for (const auto& layer : track.value("cueLine").toArray()) {
            const auto obj = layer.toObject();
            const int index = indices.value(obj.value("index").toInt(-1), -1);
            if (index < 0 || result.m_lines[index] != obj.value("value").toString()) continue;
            const auto bytes = result.m_lines[index].toUtf8();
            QList<Cue> cues;
            int previousEnd = -1;
            int length = 0;
            for (const auto& word : obj.value("cue").toArray()) {
                const auto cue = word.toObject();
                const int begin = cue.value("byteStart").toInt(-1);
                const int end = cue.value("byteEnd").toInt(-1);
                const auto start = timeMs(cue, offset);
                if (begin <= previousEnd || end < begin || end >= bytes.size() || start < 0
                    || (!cues.isEmpty() && start < cues.last().start)
                    || QByteArrayView(bytes).sliced(begin, end - begin + 1) != cue.value("value").toString().toUtf8()) {
                    cues.clear();
                    break;
                }
                length += int(QString::fromUtf8(bytes.constData() + previousEnd + 1, end - previousEnd).size());
                cues.append({start, length});
                previousEnd = end;
            }
            if (!cues.isEmpty()) result.m_cues.insert(index, std::move(cues));
        }
        return result;
    }
    return fallback;
}

int NavidromeLyrics::lineAt(double seconds) const
{
    if (!std::isfinite(seconds) || seconds < 0) return -1;
    return int(std::ranges::upper_bound(m_starts, std::round(seconds * 1000)) - m_starts.begin()) - 1;
}

double NavidromeLyrics::timeAt(int index) const
{
    return index >= 0 && index < m_starts.size() ? m_starts[index] / 1000.0 : -1;
}

int NavidromeLyrics::sungLength(int index, double seconds) const
{
    const auto row = m_cues.constFind(index);
    if (row == m_cues.cend() || !std::isfinite(seconds)) return -1;
    const auto next = std::ranges::upper_bound(*row, std::round(seconds * 1000), {}, &Cue::start);
    return next == row->cbegin() ? 0 : std::prev(next)->length;
}
