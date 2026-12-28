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

- The full-width viewing calendar displays the last 365 local dates, ending
  today. See the calendar contract below for alignment, colors and navigation.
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

## Viewing calendar

`HistoryInsights::summarize` builds a fixed 365-entry `heat` list, ordered
oldest first. `calendarOffset` counts padding before the first date from
Sunday (0) to Saturday (6). There are always 53 week columns. Row and column
come from division of the offset plus the entry index by seven. Padding
before the year and after today has no entry or hit target. The first of
each month supplies its column and month number, leaving space for the last
label at the right edge. Month and weekday strings follow the application
language.

The day level is independent of other entries. A long session cannot recolor
previous dates. Level -1 marks dates outside retention. Level 0 means no
recorded watch time. The grid and legend use the same amber accent as the
watch-time bars at 25%, 50%, 75% and 100% opacity. Levels 1 through 4 represent positive time under
30 minutes, 30 to under 60 minutes, 60 to under 120 minutes and at least
120 minutes. `calendarFrom` is the first date within both the year and the
retention window. `calendarActive` counts positive days in that intersection.
All-time metrics still use the full retention period.

`ViewingCalendar` draws the grid in one QML Canvas. The highlight and date
callout are separate items so pointer movement does not redraw the year.
Hover a swatch to read its time band. Hover a day or click to pin it. Tab
focus starts on today. Left and right move by week, up and down by day.
Escape clears the selection. This view never changes the retention setting.

`PlaybackHistoryTest::viewingCalendar` covers weekday alignments, leap day,
year bounds, month labels and intensity thresholds.
`PlaybackHistoryTest::filtersAndUsageBuckets` exercises midnight splitting,
privacy, retention, week comparisons and deletion scopes.
`AppViewModelStateTest::historyOverviewAndRetention` checks the QML-facing
summary and the combined playback filters against a temporary database.
