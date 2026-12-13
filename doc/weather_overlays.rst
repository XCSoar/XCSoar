Weather overlay integration
===========================

This note describes how weather overlays are integrated in the UI and
what invariants new overlay providers must keep.

Scope
-----

Applies to:

- RASP
- EDL
- XCTherm
- SkySight
- WeGlide Copilot (thermal and vario tiles, after the device-flow sign-in)

Code entry points:

- :file:`src/PageActions.cpp`
- :file:`src/Weather/WeatherUIState.hpp`
- :file:`src/Weather/MapOverlay/`
- provider-specific glue in :file:`src/Weather/<Provider>/`

Ownership model
---------------

Weather overlays can be active from two contexts:

- dedicated weather pages (selected through page layout)
- map pages that show the weather cursor bar

The per-overlay :cpp:`OverlaySession` tracks ownership with three flags:

- :cpp:`page_entered`: dedicated page currently owns the overlay
- :cpp:`suspended_for_pan`: dedicated page ownership is temporarily held
  while pan mode is active
- :cpp:`cursor_initialized`: user made an explicit manual selection, so
  auto-reset must not discard it

Use :cpp:`OverlaySession::HasPageOwnership()` when behavior should apply
while either entered or suspended.

Lifecycle in PageActions
------------------------

The lifecycle is orchestrated in :file:`src/PageActions.cpp`:

1. :cpp:`PageActions::ApplyPageOverlay()` selects the overlay for the
   current :cpp:`PageLayout`.
2. Provider-specific apply hooks run:

   - :cpp:`ApplyRaspOverlay(const PageLayout &)`
   - :cpp:`ApplyEdlOverlay()`
   - :cpp:`ApplyXcthermOverlay()`
   - :cpp:`ApplySkySightOverlay()`

3. Leaving a page calls :cpp:`LeaveWeatherOverlayPage()` and
   provider-specific leave hooks.
4. Entering pan mode calls
   :cpp:`SuspendWeatherOverlaysForPan()`.
5. Leaving pan mode calls
   :cpp:`ResumeWeatherOverlaysAfterPan()`.

For dedicated page entry, first-enter behavior should be explicit and
idempotent. Existing providers use :cpp:`EnterPage()` and branch on
``first_enter``.

Per-page cursor state
---------------------

Each weather map page owns both cursor axes. Entering a configured page
restores its selections; Auto values are recalculated from current GPS
time/altitude.

- RASP:

  - Each map page stores its own forecast time in
    :cpp:`PageLayout::rasp_time` (Auto, Now, or a fixed minute-of-day).
  - Entering a RASP page applies that page's field and time via
    :cpp:`Rasp::ApplyTimeFromPageLayout()`.
  - :cpp:`WeatherUIState::ResetRaspForDedicatedPage()` clears the
    effective time only when the page uses Auto
    (:cpp:`time_auto_advance` is true).
  - Time changes from the cursor bar or Weather dialog persist to the
    current page.

- EDL:

  - :cpp:`PageLayout::edl_time` stores Auto, Now, or a fixed UTC
    forecast hour.
  - :cpp:`PageLayout::edl_isobar` stores Auto or a fixed pressure level.
  - page entry applies both values before requesting the overlay.

- XCTherm:

  - :cpp:`PageLayout::xctherm_time` stores Auto or a fixed UTC hour.
  - :cpp:`PageLayout::xctherm_layer` stores Auto or a fixed altitude
    layer.
  - the download Layer, span, cache, and credentials remain global
    provider settings and are not changed by map Altitude selection.

- SkySight:

  - :cpp:`PageLayout::skysight_overlay` stores the selected layer ID.
  - :cpp:`PageLayout::skysight_time` stores Auto or a fixed forecast
    timestamp. Live tile layers always use Auto.
  - entering a SkySight page applies both values. A fixed timestamp is kept
    even when refreshed metadata no longer contains that step, so the cursor
    can show it as unavailable instead of silently changing the page.
  - the level of a layer with levels (see below) is not stored. It follows
    the aircraft until the pilot steps it, and again after a restart.

- WeGlide:

  - :cpp:`PageLayout::weglide_layer` stores the layer id.
  - :cpp:`PageLayout::weglide_time` stores Auto or a fixed Unix frame.
    Auto follows the live frame. The cursor steps 15 minutes, snapped
    to the layer interval, and does not pass the live frame.

SkySight
--------

XCSoar uses SkySight API v2 (https://skysight.io/api/).  The code is in
:file:`src/Weather/SkySight/`:

- :file:`Auth.hpp`, :file:`Account.cpp`: the OAuth client and the stored
  tokens
- :file:`Parse.cpp`, :file:`Tiles.cpp`, :file:`ForecastUtils.hpp`: response
  parsers, tile URLs, cache file names and time stepping.  They need no
  network and no canvas and are covered by ``TestSkySight``.
- :cpp:`SkySightRequest`: every HTTP request, its pacing and its errors
- :cpp:`SkySightAPI`: what to ask for and when
- :cpp:`SkySightClient`: the map overlay and the interface to the UI

Account
^^^^^^^

The pilot pairs the device with the OAuth device flow
(:file:`src/net/client/auth/DeviceFlow.hpp`,
:cpp:`RunSkySightDeviceSignIn()`).  The profile holds the access token, the
refresh token and the expiry time; there is no password.

- The refresh token is replaced on every refresh and the old one stops
  working.  The new pair is written to the profile before it is used, a
  refresh is never cancelled before shutdown, and only one runs at a time.
  If a reply is lost anyway the pilot has to pair again.
- The access token is refreshed when it has less than five minutes left,
  not earlier, because every refresh rotates the refresh token.
- The bearer token is sent to URLs below ``https://skysight.io/api/v2``
  and nowhere else.  The tile host takes signed URLs.
- ``Disconnect`` revokes the refresh token at SkySight before erasing it.
- Nothing may log a URL, a token or a response body: tile URLs carry a
  signed query and the bodies carry tokens.

Errors:

- 401 from the API: the access token is dropped and refreshed.  After
  three in a row, or ``invalid_grant`` on a refresh, the connection has
  ended and the pilot has to pair again.
- 403 ``insufficient_scope``: the pilot has to pair again
- any other 403 from the API: stop for five minutes and ask
  ``/account/status``.  While that says "no access", it is the only
  request, every five minutes.
- 403 from the tile host: the tile grant has expired.  Get a new one and
  try the tile once more.
- 429, 5xx and transport errors: :file:`SkySightRequestPolicy.hpp` backs
  off from ten seconds to ten minutes

Forecast steps
^^^^^^^^^^^^^^

``GET /layers?model=global`` lists the layers; the list is cached for twelve
hours.  ``satellite`` and ``rain`` are built in.

``GET /forecasts/latest`` answers for one place and one UTC day.  A soaring
day outside Europe spans UTC midnight, so XCSoar asks for the UTC days that
cover today and tomorrow in the pilot's time and merges the answers.  The
place is the map centre snapped to half a degree.  The answer is refreshed
every five minutes while a forecast layer with ``Auto update`` is on the
map, and its JSON is kept on disk so that cached tiles can be found without
a network.  Each step carries its publication time.

Requests to the API are at least one second apart.

Tiles
^^^^^

``POST /tiles/session`` grants signed URL templates for about fifteen
minutes.  A tile request is queued without its URL and signed from the
current grant when it starts, so a queued tile never carries an expired
signature.

Forecast tiles are requested for the exact step at the zoom level of the
map, between the layer's lowest and highest level (1 to 7).  Live tiles
take their newest time, their interval and their coverage from the status
document the grant points to.  The tile host answers 204 for a tile
without data; that is stored as an empty file and not asked for again.
Any other answer is stored only if it begins like a WebP, JPEG or PNG
image (:cpp:`SkySight::IsTileImage()`), so an error page cannot stand for
a tile.  A cache file that cannot be drawn and fails this check was
damaged on the device; it is deleted and fetched again
(:cpp:`SkySightAPI::DiscardUnreadableTile()`).

Up to four tile downloads run at once and are not paced like API
requests: a map view needs a dozen tiles for each step.

The cache file name holds the layer, its revision, the valid time, the
publication time and z/x/y (:cpp:`SkySight::MakeTileFileName()`).  A
republished forecast therefore has other file names and is fetched again.
Until its tiles have arrived, the map shows those of the earlier
publication (:cpp:`SkySightAPI::FindSupersededTile()`), so a forecast that
was preloaded does not vanish when a newer one cannot be fetched.
The signed query is not part of the name.  Forecast tiles are deleted
twelve hours after their valid time, daily ones after 48 hours, and only
when the clock can be trusted.  Files with other names were written for
the old API and are deleted.

Tiles are WebP images, coloured by SkySight.  They are decoded by libwebp,
by ImageIO on Apple and by the platform on Android, and drawn as
:cpp:`MapOverlayBitmap` with the corners of the tile.

Levels
^^^^^^

The server publishes the wave forecast as one layer for each altitude,
``wave-1000m`` to ``wave-7000m``, and says nothing else about how they
belong together.  :cpp:`SkySight::FoldLevelLayers()` makes one
:cpp:`SkySight::Layer` with the ID ``wave`` and
:cpp:`SkySight::Layer::levels` of them, so the pilot chooses "Wave" once.
Tiles are asked for and cached under the server's ID of the level on the
map (:cpp:`SkySight::Layer::GetTileLayerId()`).

Once a second :cpp:`SkySightClient::UpdateAutoLevel()` moves the layer on
the map to the level closest to the navigation altitude
(:cpp:`SkySight::ChooseLevel()`; the aircraft has to be 100 m beyond the
middle between two levels, so the map does not flip back and forth there).
:cpp:`SkySightClient::StepLevel()` ends that until
:cpp:`SkySightClient::ResumeAutoLevel()`.

Neighbours
^^^^^^^^^^

With ``Auto update`` on, :cpp:`SkySightClient::UpdateNeighbourTiles()`
also asks for the tiles one press of an arrow on the time row or the
layer row of the weather controls would put on the map: the forecast
steps before and after (:cpp:`SkySight::GetAdjacentForecastFrames()`)
and the layers before and after in the pilot's list at the step and
level they would show.  Only the tiles on the screen are asked for, the
same ones as for the map itself; other levels of a layer with levels are
not.  Live layers are left out, because an observation is out of date by
the time the pilot gets to it.

These tiles have their own purpose in the queue
(:cpp:`SkySightRequest::TilePurpose::NEIGHBOUR`): they start after the
tiles the map is waiting for and before a preload, share the two
connections of the preload, and are forgotten when the map moves on
(:cpp:`SkySightAPI::SetNeighbourTiles()`).  They are not counted as
pending downloads of a layer, and a failure is retried without telling
the pilot.  After a failure that no tile is to blame for, such as a
missing network, all of them pause
(:cpp:`SkySight::BackgroundDownloadPacer`): ten seconds at first and
twice as long after each further failure, up to about ten minutes,
until a tile has been downloaded again.  Stepping to another forecast
cancels the downloads of the one just left and queues them again as
neighbours, so that the connections serve what is on the map.

Preload
^^^^^^^

``Preload Layer`` and ``Preload Selected`` fetch, for each forecast layer,
the steps of the next eight hours
(:cpp:`SkySight::GetForecastPreloadFrames()`, 17 of them at half-hour
steps) in a square of about 500 km around the map centre at zoom levels 4
to 7 (:cpp:`SkySight::GetPreloadTiles()`): about 18 tiles for each step,
more at high latitudes, and that for each level of a layer with levels.
The map centre is taken when the pilot asks, not when the downloads
begin.

One run is for at most 5000 tiles.  If the square comes to more, the
tiles that are cached included, it is made smaller in steps of 25 km
until it fits (:cpp:`SkySight::ChoosePreloadSide()`): the pilot gets all
layers and all eight hours for a smaller area.  At 18 tiles for each
step that takes more than sixteen layers and levels, of which Wave has
seven.  The tile the centre is in remains at each zoom level, and farther
out the map falls back to the coarser tiles.  Should not even those fit,
the latest steps are left out for all layers alike; those tiles are
counted (:cpp:`SkySight::PreloadProgress::left_out`), the message at the
end reports them as not ready, and the next run fetches them because it
skips what is cached.

The preload asks for the forecast steps first, because the publication
time is part of the file names, and fails if they are not there after two
minutes: without a network, an expired access token cannot be renewed and
the request never starts.  Its tiles wait behind those the map wants, use
two of the four connections and survive panning.  A tile the queue
refuses, because an earlier download of it failed, counts as failed.  The
preload gives up after five failures in a row that no single tile is to
blame for, so it cannot run forever without a network.  Progress is shown
in the shared top-of-map download widget; cached tiles count as finished.
Live layers are not preloaded.

Dialog
^^^^^^

The SkySight cursor-bar rows are forecast time and layer. Both selections are
stored on the current configured page and restored on page entry. While the
layer of the page has levels, the bar has a third row on top for the level
(:cpp:`ControlsModel::HasLevelAxis()`): its arrows step it and its label
returns it to Auto. The row is the first one so that the other two keep
their place above the bottom edge when it comes and goes;
:cpp:`MainWindow::OnBottomWidgetResized()` gives the map the rest. The
SkySight weather panel manages the global selected-layer list, automatic
updates, offline preloading, and cache usage. ``Add to list`` changes the
layers available to every map page. ``Set active`` assigns the highlighted
selected layer to the current page in Auto time mode. More page layouts are
managed through ``Pages setup``.

With ``Auto update`` off, a page shows only what is cached; choosing a
forecast time, ``Set active`` and a preload still download.

The cache row reports the total size of the SkySight cache folder. ``Clear
downloaded data`` cancels tile downloads and a running preload before
deleting tiles and temporary files. The layer list, the forecast steps,
the account, selected layers, page configuration, and persisted API
throttle state are preserved.

Threading and async boundaries
------------------------------

Keep this split:

- UI thread: page transitions, overlay/session state, cursor-bar updates
- network/asio thread: download and parse work
- handoff back to UI: :file:`UI::Notify` callback before UI state or
  overlay updates

Do not call UI APIs (:file:`CommonInterface`, :file:`ActionInterface`,
window code) directly from network worker code.

Integration checklist for a new provider
----------------------------------------

1. Add a provider state/session member in :cpp:`WeatherUIState`.
2. Add dedicated-page apply/leave hooks in :file:`PageActions.cpp`.
3. Handle pan suspend/resume in
   :cpp:`SuspendWeatherOverlaysForPan()` and
   :cpp:`ResumeWeatherOverlaysAfterPan()`.
4. Define first-enter behavior:

   - auto mode reset/refresh path
   - manual mode preserve path via ``cursor_initialized``

5. Trigger refresh/download only from well-defined UI events
   (first enter, auto-no-data, explicit user action).
   Providers with multi-file preloads must report a stable batch progress
   total, not only the current queue depth.
6. Add unit tests for session transitions and reset rules (see
   :file:`test/src/TestWeatherUIState.cpp`).

Common pitfalls
---------------

- clearing manual selections when entering a page
- forgetting to clear ``suspended_for_pan`` on pan exit
- performing UI operations from non-UI threads
- adding provider logic without tests for enter/leave/suspend/resume

Page placement UX
-----------------

Weather dialogs provide a ``Pages setup`` button that opens
Config → Look → Pages, where map overlays (RASP, EDL, XCTherm, SkySight) and the
weather cursor bar can be assigned to pages.

Programmatic placement helpers in ``PageActions`` /
``WeatherMapOverlay::PagePlacement`` still:

- set ``bottom = WEATHER_CONTROLS`` so the shared weather cursor bar is active
- persist page layout changes to the profile
- clear provider cursor initialization so first-enter behavior
  is reapplied consistently

When the page limit (``PageSettings::MAX_PAGES``) is reached, adding a new
page must fail without mutating existing pages.
