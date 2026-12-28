# Global Playback History

## Scope

Global Playback History is the third built-in entry beside Local Playback and Link Playback. It presents replayable playback occurrences from:

- Emby
- Jellyfin
- WebDAV
- IPTV
- Local Playback
- Link Playback

Its service-selector card uses the same `Built in` status chip as Local
Playback and Link Playback so all application-owned sources are identified
consistently.

An occurrence is persisted only after libmpv reports that playback actually started. A URL validation attempt, media-details request, password prompt, or playback request that fails before that point does not create history. Replaying the same stable media target replaces its previous global-history row, so only the latest occurrence remains.

The CLI playback host now writes the same history table after actual playback
starts; `playback-history list/show/remove/clear/stats/play` queries and replays
desktop and CLI records. WebDAV targets retain the canonical remote URL for
desktop replay; output omits these addresses. Stop/reset cleanup cannot overwrite
the final real position with a zeroed player state. Private records require PIN
verification, and live service privacy is rechecked for player control. Shell
`history` continues to mean input history. See [CliDesktopParity.md](CliDesktopParity.md).

## Architecture

The module follows the existing layer boundaries:

- `Main.qml` renders the source filters, date groups, progress, availability, replay, deletion, empty state, and pagination controls.
- `AppViewModel` creates playback occurrences, throttles progress updates, resolves source-specific replay requests, and maps safe display data.
- `PlaybackHistoryListModel` exposes presentation roles and stable record ids to QML. It does not expose replay targets.
- `SessionRepository` owns the SQLite schema, migration, privacy filtering, pagination, progress updates, and coordinated deletion.
- Existing source clients resolve Emby, Jellyfin, WebDAV, and IPTV replay targets.
- `PlayerController` remains the only module that calls libmpv.

QML never queries SQLite, constructs service API requests, handles credentials, or calls libmpv.

## History overview

Both history views use the QML `HistoryOverview` component. It takes a list of
label keys, formatted values and accent colors, plus seven daily bars in local
calendar order. Each bar includes a date label, raw value, retained flag and
height relative to the peak. A dash denotes a day outside the retention window.

- Global History counts distinct saved media by their last start date.
  `SessionRepository::loadPlaybackHistoryBreakdown` groups records by date
  using the same source, service privacy and retention filters as the list.
  The first page loads these aggregates in the existing background task.
  Loading another page reuses the totals. A positive saved position on an
  unfinished record counts as in progress. An active day has at least one
  visible record. Replaying a title can move its count to another day.
- History Stats uses the daily usage counters. The weekly chart sums actual
  watch seconds across visible services. Only days with positive watch time
  contribute to the active day count and its average. Network traffic alone
  does not count as viewing.

See [HistoryInsights.md](HistoryInsights.md) for the calendar, source shares,
hourly watch counters and rolling period comparison.

### Filters and cards

Source, state and date filters combine. A finished row counts as completed
regardless of position. Other rows split into positive position (in progress)
and zero position (no saved progress). Date presets cover today or the most
recent 7 or 30 local calendar days including today. Custom ISO dates are
inclusive. Invalid, reversed and future dates are rejected. Retention always
limits the result. The source, state and range can be cleared together.

All three filters apply to counts, paginated rows, cleanup review and deletion.
Changing any filter clears the selection. The separate day-management dialog
and cumulative usage stats remain independent of the list filters.
Cards show remaining time, position and duration when known. Without a known
duration they omit the percentage and remaining time. Completed records show
a check and a full progress track.

### Motion and refresh

The two views share a 540 ms entrance in `HistoryOverview`. When opened
from a service tile, the sequence starts as the expanded tile fades away.
Metrics, daily bars and the first few rows use offsets on the same timeline.
Only newly appended rows use the list's add transition. Routine usage updates
keep the same metric and chart delegates, so only changed values animate.

The source selector uses `OptionSegmentedControl`. Its thumb moves on selection.
`HistoryLoad::Replace` keeps the last page visible during the asynchronous load.
While a switch is pending, actions on those rows are disabled. The latest
successful request replaces the summary and rows together. Rows enter from
the selected direction over 260 ms, while bar heights settle over 320 ms.
Privacy changes use `HistoryLoad::Reset` to discard the previous page immediately.
Pagination uses `HistoryLoad::Append`. After a successful single or batch delete,
`HistoryLoad::AfterDelete` reloads the loaded window in chunks of at most 500.
The model removes missing rows, keeps surviving delegates and appends replacements.
A concurrent reorder falls back to reset. The list fades and shrinks removed
cards and moves their neighbors up without resetting the scroll position.

Turning off page transitions skips the history entrance, chart interpolation,
source slide and list reveals. Hover feedback still indicates interactive items.

## Batch management

Enter **Manage** on Global History. The action bar stays at the bottom of
the viewport while scrolling. In this mode the entire row toggles selection,
including unavailable rows. Playback and immediate single-row removal are
hidden. **Select loaded** covers the loaded pages only. Loading more preserves
the checked IDs, and starts the new rows unchecked. Changing the source,
resetting the list, leaving the page or choosing **Done** clears selection.

`PlaybackHistoryListModel` maintains a set of record IDs. The `marked` role
and `selectedCount` drive the row highlights and action bar. **Delete selected**
copies the selected rows into a separate review model. The user may uncheck
individual entries, cancel without changing the original selection, or confirm
the displayed count.

**Clean up invalid records** reviews every page under the current source, state, date,
retention and privacy filters, independently of the manual selection.
`AppViewModel::findInvalidHistory` checks local metadata on a worker connection
in batches of 500 rows. Candidates are missing files with accessible parent
directories, invalid playback URLs, missing service definitions and WebDAV
targets outside their configured origin or root. Hidden services and missing
parent directories are skipped. No remote requests are sent. An offline host,
expired signed link, deleted remote item or removed playlist channel cannot be
detected by this scan alone.

Confirming a cleanup rechecks the reviewed IDs and skips recovered entries.
`SessionRepository::deletePlaybackHistoryBatch` rechecks the current source, state, date,
retention and privacy predicates inside a single SQLite write transaction.
It removes the corresponding link history by ID. Errors roll the transaction
back. Media files and daily usage statistics remain untouched. The page reports
the actual number removed and refreshes the list, overview, link history and
loaded day selection.

## Persistence Model

The `playback_history` table stores one row per stable media identity. Identity is the combination of source type, service id, and replay target, so equal titles on different services remain independent:

- Stable UUID record id.
- Source type and source service id/name.
- Source-specific replay target.
- Title and optional subtitle.
- Local playback date and UTC start/update timestamps.
- Last known position, duration, and completion state.
- Privacy classification.

Rows are ordered by playback timestamp and id, newest first. Queries are bounded to 10 records per page (`m_globalHistoryPageSize`) and use indexes on timestamp and source type; the history page shows a "load more" control while more rows remain. A unique SQLite index enforces the stable-media identity, and a new playback uses `INSERT OR REPLACE` to reset the row to the latest occurrence. Database initialization removes pre-existing duplicates by keeping the newest timestamp before creating the unique index. Existing `link_playback_history` rows are migrated with `INSERT OR IGNORE`; both tables keep the same record id for coordinated deletion and backward compatibility with the dedicated Link Playback page.

Progress writes are throttled in `AppViewModel` instead of writing on every libmpv position signal. Stop and end-of-file events force a final update. A row is complete when playback reaches EOF or at least 97 percent of a known duration. Replaying a completed row starts at zero; an incomplete row resumes from its stored position.

## Replay Targets

Replay targets are stable source identifiers whenever the source provides them:

- Emby and Jellyfin store the media item id. Replay reloads current item details and obtains a fresh playback URL through the existing official client flow, so access tokens and stale signed URLs are not persisted in global history.
- IPTV stores the channel id and reloads the saved playlist before selecting the channel.
- WebDAV stores the remote item URL. Replay accepts it only when its origin and normalized path remain inside the configured WebDAV root, then uses the existing credential/password flow.
- Local Playback stores the canonical local path and verifies that the file still resolves as a playable local video.
- Link Playback stores the normalized HTTP/HTTPS URL and validates it again before replay.

Missing local files and deleted source configurations are marked unavailable before their rows reach QML. Unavailable rows remain visible so users can understand their history, but replay is disabled.

## Privacy And Security

Normal mode excludes private history. Privacy mode includes both normal and private history, matching the existing privacy-card behavior. A record is private when either its captured privacy flag or its current service's privacy flag is set. Moving a card into private mode hides its history; moving it back does not expose occurrences captured during private playback. List, date, daily-detail and ordinary-mode deletion queries use the same rule. Stable-media replacement remains unchanged: the newest occurrence replaces the previous one.

Deleting a service with local data also deletes its global history. Hiding a service without deleting local data preserves its history rows, but marks them unavailable until the service is enabled again.

Global History, History Stats and Settings share the same retention dialog.
The saved value in `history/retentionDays` defaults to 30 and accepts 1–3650
calendar days including today. Editing or choosing a preset leaves the data
unchanged until the user saves. Shortening the period shows a permanent
deletion warning. A single transaction removes expired global records, link
history, daily usage and hourly watch time across all sources, including private records. The
cutoff is strictly before local today minus (N - 1) days.

Initialization runs cleanup. After saving, the desktop app schedules a prune
on a separate database connection. The 15-second usage timer also checks for
a date change, including after sleep. Concurrent requests are coalesced and
failed cleanup remains due for retry. On completion the app refreshes the
summary, paged rows, link history, usage stats and any loaded day selection.
Reads still filter expired dates without writing, including read-only CLI
queries. Indexes on `played_date` support cleanup.

Because pruning runs during `initialize()`, history fixtures must never use calendar dates: a hardcoded
timestamp silently leaves the retention window and the test then fails as "writes succeed, reads return
empty", which looks like a database bug. `tests/TimeFixtures.h` (`playedAt`/`stampAt`/`stampWithMsAt`/
`dateAt`/`dayAt`) anchors fixtures to `QDate::currentDate()` with small offsets (0..2 days) and is the
required pattern for `PlaybackHistoryTest` and `LinkPlaybackHistoryTest`; the same file also documents why
timestamps are built in local time before being converted to UTC (`played_date` is derived from the
local-time date, which is also the reference the prune cutoff uses).

Replay targets never enter the QML model. Display addresses remove query and fragment data, media-server tokens are not stored, WebDAV passwords remain in `CredentialStore`, and logs contain only generic lifecycle/error messages.

When clearing `QUrl` components, use explicit `QString {}` arguments. Empty braced arguments are ambiguous between the `QString` and `QUrlQuery` overloads of `QUrl::setQuery` on GCC and break Linux x86_64 and ARM64 builds.

## Media-Server API Basis

Media-server replay reuses the APIs already documented in `EmbyJellyfinApi.md`:

- Emby item details: `GET /Users/{UserId}/Items` with `Ids={ItemId}`.
- Jellyfin item details: `GET /Items/{itemId}` with `userId`.
- Existing direct-play URL resolution and `/Sessions/Playing`, `/Sessions/Playing/Progress`, and `/Sessions/Playing/Stopped` reporting remain unchanged.

Official references:

- Emby Items API: https://dev.emby.media/reference/RestAPI/ItemsService/getUsersByUseridItems.html
- Emby playback reporting: https://dev.emby.media/reference/RestAPI/SessionsService/postSessionsPlaying.html
- Jellyfin stable OpenAPI: https://api.jellyfin.org/openapi/jellyfin-openapi-stable.json

## Testing

`PlaybackHistoryTest` verifies:

- Persistence and deterministic newest-first ordering.
- Normal/private visibility rules.
- Source filtering and pagination.
- Daily aggregates, retention boundaries and physical removal after the read window is widened again.
- Position, duration, and completion updates.
- Stable-id lookup in `PlaybackHistoryListModel`.
- Coordinated deletion.
- Migration of existing Link Playback history without losing encoded replay URLs.
- Replacement of repeated playback for the same stable media target and cleanup of pre-existing duplicates.

`AppViewModelStateTest::historyOverviewAndRetention` exercises the shared QML
dialog, input validation, cancellation, deletion, summary pagination, privacy
and watch time across services using temporary settings and a temporary database.

`AppViewModelStateTest::historyBatchReviewAndCleanup` covers cross-page
selection, cancellation, source changes, hidden services, offline directories,
private rows, recovery before confirmation and actual deletion counts.
`PlaybackHistoryTest::batchSelectionAndAtomicRemoval` also simulates failure
halfway through a coordinated delete to verify rollback.

`LinkPlaybackHistoryTest` additionally verifies privacy filtering for the legacy page. Manual verification should cover all six sources, completed and resumable rows, unavailable local/source states, private-mode switching, source filters, pagination, deletion, and both mouse and keyboard/remote activation.
