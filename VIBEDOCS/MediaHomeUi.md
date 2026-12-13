# Media Service Home UI

## Scope

The media home presentation is implemented in `qml/Main.qml` and consumes only
models and commands exposed by `AppViewModel`; it does not issue network
requests or parse server responses. Emby offers both trendy and traditional
layouts. Jellyfin offers the same two layouts through an independent setting.

## Layout

The trendy home follows a cinematic, vertically scrollable structure:

1. A full-width featured backdrop driven by up to eight recommended series
   from the active Emby or Jellyfin server, with continue-watching as the
   fallback data source.
2. A floating toolbar with an explicit return-to-services action, service
   identity, and translucent icon-and-text search and refresh controls
   (`HeroToolbarButton` uses a dark translucent background over artwork).
   The detail page reuses the same pills for its floating overlay actions
   (back at top-left and search at top-right), replacing the earlier
   solid circular back button and icon-only capsule. The detail search popup
   replays the home search expand-from-button transition (220ms grow out of
   the pill, 150ms collapse back, x/y anchored to the button via mapToItem).
3. A landscape continue-watching rail with playback progress.
4. A landscape library rail using the server-provided library artwork.

The normal application toolbar is hidden on the trendy media home. Library,
search, settings, traditional home, and other views use the shared toolbar.

Clicking a continue-watching card (trendy and traditional rails) expands the
poster itself to full window via the shared `serviceTransitionOverlay` in
poster mode (`root.openMediaCardFromCard(card.posterItem, …)`): the growing
surface is filled with the card artwork (no brand tile/halo/emblem/title),
then releases onto the detail page like a service-card transition. Poster
transitions are one-shot (`finishTransition` clears `hasSource`) so a later
“back to services” shrink never reuses a stale poster rectangle.

The traditional media home restores the standard application toolbar and page
spacing for either Emby or Jellyfin. It presents portrait continue-watching
cards in a horizontal rail and libraries in a responsive grid. Traditional
cards preserve the series-name and season/episode metadata added to the trendy
home.

## Data Contract

`AppViewModel::recommendedItems` is populated from Emby's official
`GET /Users/{UserId}/Suggestions` endpoint with `IncludeItemTypes=Series`, or
Jellyfin's official `GET /Items/Suggestions` operation with `type=Series`.
Failed or empty recommendation responses fall back to `continueItems`, so
recommendation availability never blocks the home screen.

The featured area reuses `MediaItemListModel` roles populated by the service
layer:

- `backdropImageUrl`, falling back to `continueImageUrl`
- `name` and `seriesName`
- `overview`
- `communityRating`, `productionYear`, `officialRating`, and `runTime`
- season and episode indexes
- `playedPercentage`

Recommended-series selection calls `AppViewModel::openRecommendedItem` and
uses the existing details flow. Continue-watching selection still calls
`AppViewModel::openContinueItem`, and library selection still calls
`AppViewModel::openLibrary`.

Layout selection is exposed independently by `AppViewModel::embyHomeLayout`
and `AppViewModel::jellyfinHomeLayout`. Switching a layout does not trigger
additional requests; both presentations reuse `continueItems`, `libraries`,
and the existing details/navigation commands.

## Interaction Rules

- The home page is cache-first. `AppViewModel` stamps `m_lastHomeRefreshAt` on
  every real `refreshHome()`; re-entering the home view within 2 minutes with
  the same session and populated rails (`reuseCachedHomeData()`) keeps the
  in-memory data on screen, skips the loading panel, and schedules a quiet
  `backgroundRefreshHome()` after 650 ms (one transition beat). The quiet pass
  (`m_homeCacheRefreshing`, single-shot) routes the three home fetches through
  the same network calls but with `quiet = true`: callbacks swap models in
  place, never touch `homeLoading`/spinner, and failures only log (cached
  rails stay). `invalidateHomeLoading()` (leaving home) and `openLibrary()`
  stop the warm timer and drop the flag so responses can never swap rails
  while another page or server is visible; the quiet pass also bumps
  `m_homeRequestGeneration` so its own stale callbacks self-cancel.
- The trendy/traditional home Loaders stay `active` while logged in (not only
  while visible) so returning from details/library/search is a plain reveal
  instead of an asynchronous delegate rebuild that flashed the loading panel
  over perfectly good cached data. The loading panel still covers the first
  incubation (`status !== Ready`) and the empty-models first fetch.

- The featured entry advances every ten seconds and is limited to eight dots.
  Selecting a dot restarts the ten-second interval.
- Featured backdrop images use Qt's shared image cache so the same URL can be
  reused when the carousel returns to an entry.
- The primary featured action opens the existing details flow; it does not
  bypass playback URL resolution.
- Vertical mouse-wheel input scrolls the page. Horizontal touchpad input, or
  Shift plus mouse wheel, scrolls the media rails.
- Emby omits the left and right navigation buttons from the continue-watching
  rail in both layouts. Drag, touchpad, and wheel navigation remain available.
  Jellyfin retains its explicit rail navigation buttons.
- Search opens as a focused input popup from the compact toolbar button and
  closes when navigation moves to the results view.
- The combined server button returns to the source selector; search and refresh
  actions remain grouped at the top right. Refresh reloads recommendations,
  continue watching, and libraries through `AppViewModel::refreshHome`.
- On Windows, the empty space between the server button and the right-side
  actions is a native window-move area. Dragging it moves the frameless window,
  while double-clicking toggles maximized and normal states without intercepting
  the adjacent toolbar actions.
- Trendy and traditional roots are asynchronous, mutually exclusive loaders.
  `traditionalHomeSelected` tracks the active server's layout preference
  across navigation. `useTraditionalMediaHome` additionally checks the current
  view for toolbar visibility. This keeps the traditional tree alive when
  opening a library, search or details.
- Loading indicators use the shared rectangle-dot spinner and render-thread
  rotation animator instead of `BusyIndicator`, avoiding a first-use control
  effect cost when a service is opened.

## Poster-driven home background

The trendy Emby and Jellyfin home pages share `PosterAtmosphere` in
`qml/Main.qml`. The carousel exposes the incoming delegate's artwork. When the
image becomes ready, `grabToImage` requests a 96 × 48 sample of that image
alone. The overlay, text and controls are outside the sampled item. The
sample reuses the loaded artwork and requires no additional server request.

`AppViewModel::featuredColors` reduces the sample to 48 × 24 pixels and
averages the left, center and right thirds independently. Alpha and channel
range weight each pixel. The saturation and brightness limits keep very
dark or washed-out artwork usable. QML retains three colors and blends
them into the page background behind the continue and library rails.
`qml/poster-fade.frag` blends the bottom 46% of the artwork into the same
left, center and right colors and theme overlay used by the lower gradient.
The shader uses smoothstep easing and starts the fade later behind the
synopsis, limiting it to the bottom 134 logical pixels on the left. It draws
directly over the artwork without sampling a second texture. Both slides
fill the same clipped area. The gradient stays fixed over the slides as
the images scale, keeping its horizontal origin aligned with the rails.

The Qt Quick software backend uses a five-stop vertical gradient that
meets the lower gradient at the center tint. `PosterImage` draws the
thumbnail directly with rectangular clipping on this backend because
the rounded mask requires `MultiEffect`.

In light mode, `posterTint` keeps each sampled hue and sets HSL lightness
to 73%. Saturation scales with the sample's HSV saturation, capped at 86%.
The light gradient retains 82% of the tint at the hero edge, then
76% and 46% of the three-zone tint at 22% and 62% of the lower area.
It fades to the theme background at the bottom. The continue count,
empty state and metadata use `mediaMuted` for contrast on tinted surfaces.

Only the current and incoming slides have image sources. The current slide
stays visible while the incoming image loads and `PosterPalette` samples it.
On the software renderer, a minimum incoming opacity of 1/255 keeps the image
available to `grabToImage`. A sample is accepted only when the image, source
and ready state still match.

The sample starts an 840 ms crossfade and three color animations with the same
InOutCubic easing. The outgoing image grows to 101.8% while the incoming image
settles from 104.5%. At the midpoint the caption, details action and active dot
switch together. A click during the dissolve updates the next destination.
Disabling page transitions makes the switch immediate once the sample arrives.
Empty or failed images return to the theme background. A model replacement or
reset returns the carousel and its indicator to the first item.

For visual verification, switch among contrasting posters, quickly select
several dots, scroll to the library, navigate away and back, and replace
the recommended list with an empty list. Check the active dot, image and
background together in both themes. Include a missing image and an empty URL.
Resize the window with the second poster selected, then check that the
left and right edges stay aligned with the background. Repeat with
`QT_QUICK_BACKEND=software` and check the thumbnails below the fade.

## Card Presentation

The featured area targets 58% of the home height. It collapses to 218 logical
pixels when both featured sources are empty. The primary action is labeled
“View details” for both sources. Artwork and controls share a horizontal inset.
The featured and detail backdrop images request a source width of 1920 pixels.

The modern home fits whole cards across the viewport with 16 logical pixels
between them. Continue-watching cards use 16:9 artwork, a progress bar over
the bottom edge and title metadata below. Episodes put the series name first
and group season, episode number and episode title on the second line.
Library cards use wide server artwork and an
optional item-count badge. Library and search grids use unframed portrait
posters with a 2:3 aspect ratio and one extra row of scroll cache. All grids
place titles below the image, matching the home hierarchy without
nested decorative cards. All of these surfaces reuse `PosterImage`, which uses
a standalone `QtQuick.Effects.MultiEffect` to render its hidden image source
through a sibling alpha mask matching the configured corner radius. The effect
must remain separate from `PosterImage.layer.effect`: with Qt 6.7, assigning a
masked `MultiEffect` directly to that layer produces a transparent result.
Ordinary `Item.clip` remains enabled for the rectangular bounds but is not
relied upon for rounded corners. Once an image is ready, the frame background
becomes transparent and no outline is drawn, preventing a one-pixel halo at
the antialiased mask edge. Trendy home continue-watching and library artwork
use a 12-pixel mask radius so wide covers retain visibly rounded corners.

`MediaActionButton` and `WatchProgress` use the `mediaAccent` token (#FFAA45).
The player uses it for elapsed video time in both control layouts. The details
view groups title, episode, metadata, overview and playback on the left.

### Movie and series details

`PosterPalette` samples the active backdrop at 96 × 48 after it loads. Home
and details share this sampler. Details blend the middle tint into the theme
behind the synopsis and fade it into the episode and cast rows. The hero grows
with the content when a three-line synopsis expands. Selecting a different
title collapses the previous synopsis.

`AppViewModel.detailInfo` exposes the community rating, original title,
directors, principal cast, playback target and its media badges. The date and
country share the metadata row. Missing stream fields omit their badges.
Episode counts use the whole series when the server supplies consistent
counts. The fallback explicitly labels the selected season.

Verify a narrow window with a long synopsis, switch themes, and check the
episode highlighted in the rail against the play button. The heart toggles
favorites. The watched control applies to the open movie, episode or entire
series. Start over acts on the episode named on the primary button.
The series title falls back to the item name when the server supplies no logo
or series name. The rating star appears only when the item has a rating.

#### Media information

Below the cast, `StreamInfoCard` renders each video and audio stream in
`detailInfo.streams` for the current playback target. The horizontal list
sizes its cards from the available width and the largest row count. It shows
navigation arrows when more tracks are available. The default audio track
appears first among the audio cards. Both video and audio cards show the
same checkmark when the server sets `IsDefault` to true.
Rows use translation keys and plain text values. Hover over a shortened value
to read it in full. Missing fields are omitted and an empty list hides the section.

Check a movie with multiple audio languages at 980 px and at desktop width,
then switch seasons and confirm the information follows the highlighted
episode. `AppViewModelStateTest::detailActions` covers both services.

Design references include the [Firecore direct-mode examples](https://firecore.com/blog/infuse-77-direct-mode)
and [Infuse 8 detail layouts](https://firecore.com/blog/infuse-8-now-available).
Server fields follow the [Emby items response](https://dev.emby.media/reference/RestAPI/ItemsService/getUsersByUseridItems.html)
and [Jellyfin BaseItemDto](https://typescript-sdk.jellyfin.org/interfaces/generated-client.BaseItemDto.html).

Reference: <https://doc.qt.io/qt-6/qml-qtquick-effects-multieffect.html>

## Verification

The UI was compiled through the Qt QML cache generator and rendered against a
saved Emby session at 125% Windows display scaling. The home hero, scrolled
library rail, and library item grid were inspected using DPI-aware window
captures. Final verification must continue to include a full application build.

## Windows memory measurements before the media layout update

An isolated Qt 6.7.3 Debug process loaded the compiled `VibePlayer.Main` module
with a temporary database. The fixture used 17 libraries, 17 titles, 36 episodes
and 24 people. The control run used the same models with empty artwork URLs.
Values are process private working set in MiB, measured with the window open.

| Stage | Local JPEG artwork | Empty artwork URLs |
| --- | ---: | ---: |
| Services | 304 | 306 |
| Home | 482 | 404 |
| Details | 552 | 426 |
| Details after five home/details round trips | 547 | 436 |
| Player UI without decoding | 581 | 475 |
| Back to details | 582 | 476 |
| After releasing hidden window scene graphs | 566 | 460 |

The first services screen had 2,455 Qt Quick items, 457 visible. The page stack
already contained 352 items for settings and 218 for the M3U8 manager. Item
counts describe the object tree. Measuring the memory saved by lazy loading
requires a separate build with those pages deferred.

Details retained 25 unique local images. The 126 MiB difference between runs
includes rendering and cache effects. The image dimensions alone account for
about 51 MiB at four bytes per pixel. The item count on details was 3,309
both before and after the five round trips. The resource release step was a
diagnostic operation. Playback, process commit and GPU memory require separate
measurements.
