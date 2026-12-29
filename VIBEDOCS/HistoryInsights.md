# Viewing insights

## Inputs and ownership

The History Stats page summarizes time spent playing across the visible services.
The inputs are independent of the replay list. Seeking, replaying an item, and
removing a resume point do not rewrite accumulated time. Desktop playback now
includes local files and direct links. The CLI player also counts local files.

- `forEachUsageHour` in `DailyUsageStat.h` splits elapsed playback seconds at
  local hour boundaries. The desktop accumulator keeps the original date and
  hour through delayed flushes or retries. Paused time is excluded.
- `SessionRepository::addDailyUsage` updates daily totals and the corresponding
  hourly bucket in one transaction for positive watch time. Traffic alone only
  updates daily counters. The new `hourly_watch_stats` key is local date,
  service ID, captured privacy and hour (0–23). No media identifiers or URLs
  are stored here. The existing daily counters remain authoritative.
- The hourly table starts empty on upgrade. Earlier totals cannot identify the
  viewing hour. Do not derive hours from a last-play timestamp or a seek position.
- Both reads filter captured privacy and current server privacy. The shared
  retention transaction removes expired hourly and daily data, including
  private data. A local day includes midnight at the beginning of that day.

## Aggregation and presentation

`AppViewModel::refreshUsageStats` uses a worker connection. Reads are coalesced
and stale results discarded. Privacy and retention changes invalidate the
visible summary. `HistoryInsights::summarize` accepts the daily rows, 24 hourly
totals, a reference date and retention days. The output contains daily-detail
rows, traffic totals, watch totals and a QML summary. No chart issues SQL.

- The personal review at the top of the page covers the current local month.
- The viewing calendar offers rolling windows of 30, 90, 180 and 365 days.
  The other charts and the daily list keep their original scopes.
- Ring segments aggregate positive watch time by service type across the full
  retention window. Hover a legend entry to isolate its segment. Empty data
  leaves the track neutral.
- The 24 bars aggregate by local hour across the same window. The default
  highlight is the busiest tracked hour. Hover to read a different hour.
- Two adjacent seven-day windows end today and seven days ago. Each compares
  watch seconds, distinct active dates and total traffic including keep-alive.
  A positive value following zero is labeled new. If retention is shorter than
  14 days the comparison is unavailable. Increasing retention cannot restore
  already pruned data.

## Monthly viewing review

`HistoryInsights::monthReview` uses daily watch seconds across visible sources.
The period starts on the later of the first day of the current month and the
retention cutoff. The view shows the retained start date for a partial month.
The active-day average excludes days with no viewing. The current streak runs
back from today across month boundaries until a day with no watch time or the
retention cutoff. A day with traffic alone cannot extend a streak.

Comparison uses the first day of the previous month through the corresponding
day of that month, clamped to month end. A percentage is shown only if the
retention period includes that full interval and its watch time is positive.
Increasing retention cannot recover deleted data. Earlier gaps in retained
data cannot be distinguished from days without use.

`MonthlyViewingReview` uses the existing overview entrance clock to reveal
the metrics and count up the watch time. The background curves are decorative
and are drawn once per size or theme change.

## Viewing calendar

`HistoryInsights::summarize` builds one chronological year of day details and
a small `windows` map with offsets, labels, totals and source shares for each
preset. Statistics are calculated on the worker. Switching ranges or selecting
cells does not query SQLite. Each day contains a date, watch seconds, total
traffic including keep-alive, intensity level and watch shares by source type.

`ViewingCalendar` initially chooses the shortest preset covering the retention
period, capped at a year. The user can change the window without modifying the
retention setting. All windows end today. `offset` counts padding before the
first date from Sunday (0) to Saturday (6). There are enough columns to include
every date, including partial weeks. Padding has no hit target. Month labels
use the first of each month, plus a label for a partial first month when space
permits. The 30-day view shows the most recent peak day when several dates tie.

The day level is independent of other entries. A long session cannot recolor
previous dates. Level -1 marks dates outside retention. Level 0 means no
recorded watch time. The grid and legend use the same amber accent as the
watch-time bars at 25%, 50%, 75% and 100% opacity. Levels 1 through 4 represent positive time under
30 minutes, 30 to under 60 minutes, 60 to under 120 minutes and at least
120 minutes. The footer starts at the first retained date in the window.
Outside-retention cells are visually distinct and cannot open playback history.

A single Canvas draws the grid. A moving gradient mask reveals cells from
left to right on entry and range changes. It follows the page transitions
setting and does not replay during ordinary data refreshes. The highlight
and date callout move independently without repainting the grid.

Hover a swatch to read its time band. Click a date to replace the range
summary with daily details. The year view expands below the grid. Tab focus
starts on today. Left and right move by week, up and down by day. Escape or
the close button returns to the overview. The daily action opens Global
History for that exact local date with all sources and playback states.
That list contains the latest saved start per media identity. Replays and
deletions can leave fewer entries than the accumulated usage suggests.

`PlaybackHistoryTest::monthReviewAndWindows` covers the comparison baseline,
leap-year month end, active days, retention, streak, sources and range totals.
`PlaybackHistoryTest::viewingCalendar` covers weekday alignments, leap day,
year bounds, month labels and intensity thresholds.
`PlaybackHistoryTest::filtersAndUsageBuckets` exercises midnight splitting,
privacy, retention, week comparisons and deletion scopes.
`AppViewModelStateTest::historyOverviewAndRetention` checks the QML-facing
summary and the combined playback filters against a temporary database.
