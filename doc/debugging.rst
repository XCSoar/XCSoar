===============
Debugging Tips
===============

Overview
--------

XCSoar offers several ways to debug and explore behaviour without flying:

- **In-app replay and simulator** — built into the main binary (desktop)
- **NMEA/IGC utilities** — ``FeedNMEA``, ``EmulateDevice``, ``Run*`` tools
- **Scripting** — Lua ``init.lua`` and :doc:`lua` replay bindings
- **Native debugger** — :program:`gdb` with XCSoar pretty-printers

Build utilities with ``make debug`` or ``make everything``; see
:ref:`development-workflow` in :doc:`build`. Full utility reference:
:doc:`test_debug_utilities`.

Built-in replay and simulator
-----------------------------

On **Linux and macOS desktop** builds, start XCSoar directly in replay or
simulator mode from the command line::

  ./output/UNIX/bin/xcsoar -replay=flight.igc
  ./output/UNIX/bin/xcsoar -simulator
  ./output/UNIX/bin/xcsoar -fly -profile=test/data/issue-2661/trail-on.prf

``-replay=PATH`` loads an IGC (or other supported log) at startup and
plays it at 6x. ``-replay-speed=N`` sets another rate (``1`` is real
time, ``0`` pauses). The replay dialog can change the rate afterwards.
``-simulator`` skips the fly/sim prompt and opens simulator mode (manual
position/speed control — useful for UI testing). ``-profile=FNAME`` loads
a settings profile; ``-datapath=PATH`` selects an alternate data directory
(for example a minimal tree under :file:`test/data/`).

See ``./output/UNIX/bin/xcsoar --help`` for all desktop options.

On Android the same choice is an intent extra, read when the native
code starts. Stop XCSoar first; a process that is already running
ignores it. The package name below is the one you installed
(``org.xcsoar`` or ``org.xcsoar.foss``)::

  adb shell am force-stop org.xcsoar.foss
  adb shell am start -n org.xcsoar.foss/org.xcsoar.XCSoar \
      --es org.xcsoar.startup simulator

Use ``fly`` instead of ``simulator`` to skip the prompt in fly mode.
Any other value leaves the prompt in place. The same extras are on
the launcher icon: hold it and choose Fly or Simulator. That also
applies only when XCSoar is not already running. Files opens the
data directory in the system file manager. Opening an IGC file
starts simulator mode and replays that flight at 6x; a running
XCSoar replays the new file too.

Replaying NMEA into a running XCSoar
------------------------------------

To feed recorded NMEA into XCSoar over the network (e.g. with Condor or
another simulator sending to a TCP client):

1. In XCSoar device configuration, add a **TCP client** device with IP
   ``127.0.0.1`` and port ``4353``.

2. Build and run ``FeedNMEA`` (see :doc:`test_debug_utilities`)::

     make -j$(nproc) output/UNIX/bin/FeedNMEA
     cat test/data/driver/FLARM/pflaf01.nmea | ./output/UNIX/bin/FeedNMEA tcp 4353

``FeedNMEA`` can also write to a serial port or act as a TCP/UDP server;
see :doc:`test_debug_utilities` for other port modes.

Device and port debugging
-------------------------

- ``EnumeratePorts`` — list serial/TTY devices on the host
- ``EmulateDevice`` — respond to XCSoar as a FLARM, Vega, or ATR833 device
- ``RunDeviceDriver`` — pipe NMEA through a driver parser on stdin
- **socat** — monitor bidirectional serial traffic (Debian package ``socat``)

Details and examples: :doc:`test_debug_utilities` (device utilities and
socat section).

Component testing with Run* utilities
-------------------------------------

Standalone programs exercise one subsystem at a time (task engine, wind
computer, analysis dialog, renderers, …) using ``DebugReplay`` on IGC/NMEA
files. Examples::

  ./output/UNIX/bin/RunTask task.xct test/data/01lz1hq1.igc
  ./output/UNIX/bin/RunAnalysis FLARM test/data/01lz1hq1.igc
  ./output/UNIX/bin/RunDeviceDriver FLARM < test/data/driver/FLARM/pflaf01.nmea

See :doc:`test_debug_utilities` for the full list and patterns.

Lua scripting and automated replay
----------------------------------

Place ``init.lua`` in the XCSoar data directory (``lua/init.lua`` under
``-datapath``) to run scripts at startup. The replay API can bulk-process a
log without stepping through the UI manually — useful for profiling map
draw or backend paths::

  xcsoar.replay.start("test/data/issue-2661/short_2026-06-20_11-47.nmea")
  xcsoar.replay.process_all()

``xcsoar.key.press`` queues a key on that same UI event queue, so a
script can drive menus or pan the map. The UI handles the key after
the call returns. Names include ``LEFT``, ``RIGHT``, ``UP``,
``DOWN``, ``ESCAPE``, ``RETURN``, ``F1`` and ``F2`` (:ref:`lua.key`)::

  xcsoar.key.press("F1")
  xcsoar.key.press("RIGHT", 30)

Experiment with scripts using ``RunLua`` (see :doc:`lua`). Replay
bindings: :ref:`lua.replay`.

GNU debugger (gdb)
------------------

XCSoar ships gdb pretty-printers for common types (``GeoPoint``, angles,
etc.). Usage and examples: **Debugging XCSoar** in :doc:`architecture`::

  gdb -ex "source tools/gdb.py" output/UNIX/bin/xcsoar

``Run*`` utilities are small standalone binaries and are often easier to
debug under :program:`gdb` or :program:`valgrind` than the full application.

Redraw counter overlay (e-ink)
------------------------------

To see how often the display actually presents a frame (important on
slow e-ink screens), build with ``DRAW_REDRAW_COUNTER=y``::

  make -j$(nproc) TARGET=UNIX USE_CCACHE=y DRAW_REDRAW_COUNTER=y

The flag is defined in :file:`build/options.mk` (default ``n``). When
enabled, each ``TopWindow::Expose()`` / framebuffer flip draws a
high-contrast overlay in the top-left corner::

  R:<total>  <hz>/s

``R`` is the lifetime present count; the rate is frames over the last
one-second window (it stays ``0.0/s`` until the first full second).
The overlay is paint-only (it does not capture mouse or touch).

On Kobo, or any build where ``HasEPaper()`` is true, use the overlay
while scrolling lists and panels. Paths already gated by ``HasEPaper()``
(for example list pixel pan and kinetic scrolling) should keep the rate
low; spikes mean something is still forcing full-screen presents.
The same make flag works for ``TARGET=KOBO`` and ``OPENGL=n`` builds.

Clean or rebuild affected objects when toggling the flag; mixed objects
with and without ``-DDRAW_REDRAW_COUNTER`` are not reliable.

Process-load overlay
--------------------

To draw XCSoar CPU percent, map-paint time, and topography polygon /
vertex counts on the map, build with ``DEBUG_PROCESS_LOAD=y``::

  make -j$(nproc) TARGET=UNIX USE_CCACHE=y DEBUG_PROCESS_LOAD=y

The flag is defined in :file:`build/options.mk` (default ``n``). When
enabled, a sparkline overlay in the top-right of the map shows process
CPU (all threads, 100% is one core, averaged over ~250 ms), peak
map-paint time in that window, and topography polygon / vertex counts
from the last frame, plus the four layers with the most submitted
vertices. E-paper builds skip the overlay. The same per-layer vertex
counts are written to the log every two seconds
(``OpenGL: Topo vtx name=count``).

For Xcode builds on iOS and macOS, set ``DEBUG_PROCESS_LOAD=y`` in
:file:`darwin/.env`; :file:`darwin/build.sh` passes it to make.

Clean or rebuild affected map-window objects when toggling the flag;
mixed objects with and without the define are not reliable. Do not
ship production builds with this option enabled.

Force all map overlays
----------------------

To exercise map HUD overlays drawn by ``GlueMapWindow`` at once,
build with ``DEBUG_ALL_MAP_OVERLAYS=y``::

  make -j$(nproc) TARGET=UNIX USE_CCACHE=y DEBUG_ALL_MAP_OVERLAYS=y

For Xcode builds on iOS and macOS, set ``DEBUG_ALL_MAP_OVERLAYS=y`` in
:file:`darwin/.env` instead; :file:`darwin/build.sh` passes it to make.

The flag is defined in :file:`build/options.mk` (default ``n``) and
adds ``-DDEBUG_ALL_MAP_OVERLAYS=1``. When enabled, it forces the
thermal band, FLARM alarm-level icon (not the FLARM traffic gauge
widget), stall-ratio line, pan chrome, map-title placeholder,
final-glide bar, and vario bar. The lower-left labels are forced
too: yellow "No polar", red "GPS not connected", yellow "GPS
waiting for fix", and yellow "Battery low". Missing sensor data is
filled with placeholders so layout and collision can be tested
without live traffic or a real flight. Separate MainWindow gauges
(``GaugeFLARM``, thermal assistant) are unchanged.

Clean or rebuild affected map-window objects when toggling the flag;
mixed objects with and without the define are not reliable. Do not
ship production builds with this option enabled.

iOS and macOS
-------------

Use LLDB via Xcode or the VS Code iOS Debug extension; see **Debugging for
iOS and macOS** in :doc:`build`. Run ``make check-ios-sim`` for automated
simulator tests.
