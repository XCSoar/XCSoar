// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Startup.hpp"
#include "Version.hpp"
#include "Interface.hpp"
#include "ActionInterface.hpp"
#include "Components.hpp"
#include "NetComponents.hpp"
#include "BackendComponents.hpp"
#include "DataComponents.hpp"
#include "DataGlobals.hpp"
#include "ui/canvas/Features.hpp" // for SOFTWARE_ROTATE_DISPLAY
#include "Profile/Profile.hpp"
#include "Profile/Current.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Map.hpp"
#include "Profile/Settings.hpp"
#include "Profile/TrackingProfile.hpp"
#include "Asset.hpp"
#include "Hardware/CPU.hpp"
#include "Simulator.hpp"
#include "InfoBoxes/InfoBoxManager.hpp"
#include "Terrain/RasterTerrain.hpp"
#include "Terrain/AsyncLoader.hpp"
#include "io/ZipArchive.hpp"
#include "Message.hpp"
#include "Weather/Rasp/RaspStore.hpp"
#include "Weather/Rasp/Configured.hpp"
#ifdef HAVE_HTTP
#include "Weather/SkySight/SkySightClient.hpp"
#endif
#include "Input/InputEvents.hpp"
#include "Input/InputQueue.hpp"
#include "Dialogs/Message.hpp"
#include "Dialogs/StartupDialog.hpp"
#include "Dialogs/dlgSimulatorPrompt.hpp"
#include "Dialogs/dlgQuickGuide.hpp"
#include "Language/LanguageGlue.hpp"
#include "Language/Language.hpp"
#include "Protection.hpp"
#include "LogFile.hpp"
#include "UtilsSystem.hpp"
#include "FLARM/Glue.hpp"
#include "Logger/Logger.hpp"
#include "Logger/NMEALogger.hpp"
#include "Logger/GlueFlightLogger.hpp"
#include "Waypoint/WaypointDetailsReader.hpp"
#include "Blackboard/DeviceBlackboard.hpp"
#include "MapWindow/GlueMapWindow.hpp"
#include "Device/Factory.hpp"
#include "Device/device.hpp"
#include "Device/MultipleDevices.hpp"
#include "Topography/TopographyStore.hpp"
#include "Topography/TopographyGlue.hpp"
#include "Audio/Features.hpp"
#include "Audio/GlobalVolumeController.hpp"
#include "Audio/VarioGlue.hpp"
#include "Audio/VolumeController.hpp"
#include "CommandLine.hpp"
#include "MainWindow.hpp"
#ifdef HAVE_HTTP
#include "Dialogs/NOTAM/NOTAMMessageListener.hpp"
#endif
#include "Computer/GlideComputer.hpp"
#include "Computer/GlideComputerInterface.hpp"
#include "Computer/Events.hpp"
#include "Monitor/AllMonitors.hpp"
#include "MergeThread.hpp"
#include "CalculationThread.hpp"
#include "Replay/Replay.hpp"
#include "DataFilePath.hpp"
#include "LocalPath.hpp"
#include "system/FileUtil.hpp"
#include "io/FileCache.hpp"
#include "io/async/AsioThread.hpp"
#include "io/async/GlobalAsioThread.hpp"
#include "net/http/Init.hpp"
#include "net/http/DownloadManager.hpp"
#include "net/client/tim/Glue.hpp"
#include "Hardware/DisplayDPI.hpp"
#include "Hardware/DisplayGlue.hpp"
#include "Screen/Layout.hpp"
#include "ui/display/Display.hpp"
#ifdef USE_WAYLAND
#include "ui/display/wayland/Scale.hpp"
#endif
#include "util/Compiler.h"
#include "NMEA/Aircraft.hpp"
#include "Waypoint/Waypoints.hpp"
#include "Waypoint/WaypointGlue.hpp"
#include "Waypoint/Factory.hpp"
#include "Storage/StorageManager.hpp"
#include "DataLayoutMigration.hpp"
#include "DeviceFile.hpp"

#include "Airspace/AirspaceWarningManager.hpp"
#include "Airspace/Airspaces.hpp"
#include "Airspace/AirspaceGlue.hpp"
#include "Airspace/ProtectedAirspaceWarningManager.hpp"

#include "Task/TaskManager.hpp"
#include "Task/ProtectedTaskManager.hpp"
#include "Task/DefaultTask.hpp"
#include "Engine/Task/Ordered/OrderedTask.hpp"
#include "Operation/VerboseOperationEnvironment.hpp"
#include "Operation/PluggableOperationEnvironment.hpp"
#include "Operation/SubOperationEnvironment.hpp"
#include "Widget/ProgressWidget.hpp"
#include "PageActions.hpp"
#include "Weather/Features.hpp"
#include "Weather/NOAAGlue.hpp"
#include "Weather/NOAAStore.hpp"
#include "Plane/PlaneGlue.hpp"
#include "Session/SessionState.hpp"
#include "Atmosphere/Pressure.hpp"
#include "Atmosphere/Temperature.hpp"
#include "time/Stamp.hpp"
#include "UIState.hpp"
#include "Tracking/TrackingGlue.hpp"
#include "Units/Units.hpp"
#include "Formatter/UserGeoPointFormatter.hpp"
#include "thread/Debug.hpp"

#include "lua/StartFile.hpp"
#include "lua/Background.hpp"
#include "Repository/FileType.hpp"
#include "Repository/Glue.hpp"

#include "util/ScopeExit.hxx"

#include <limits>

#ifdef ENABLE_OPENGL
#include "ui/canvas/opengl/Globals.hpp"
#include "ui/canvas/opengl/Dynamic.hpp"
#else
#include "DrawThread.hpp"
#endif

#ifdef ANDROID
#include "Android/Main.hpp"
#include "Android/NativeView.hpp"
#endif

#ifdef KOBO
#include "Kobo/System.hpp"
#endif

#ifdef __APPLE__
#include "Apple/Services.hpp"
#include "Apple/BackgroundSave.hpp"
#include "Apple/DarkMode.hpp"
#endif

#ifdef HAVE_EDL
#include "Weather/EDL/Glue.hpp"
#endif

static TaskManager *task_manager;
static GlideComputerEvents *glide_computer_events;
#ifdef HAVE_EDL
static EDL::Glue *edl_glue;
#endif
static AllMonitors *all_monitors;
static GlideComputerTaskEvents *task_events;
static DeviceFactory *device_factory;

/** @see WasStartupCancelledByUser() */
static bool startup_cancelled_by_user = false;

#ifdef SIMULATOR_AVAILABLE

/**
 * The startup mode is needed before a profile is chosen, so it is
 * kept in the session file, not in a profile or a device file.
 */
static StartupMode
LoadStartupMode() noexcept
{
  if (const auto mode = Session::GetStartupMode(Session::Settings()))
    return *mode;

  /* XCSoar 7.47 kept it in "device.xcd".  Move it now: the profile
     may load a named device file, which does not have it. */
  DeviceFile::Load();
  const auto mode = Session::GetStartupMode(DeviceFile::Map());
  if (!mode)
    return StartupMode::ASK;

  Session::Settings().Set(ProfileKeys::StartupMode, int(*mode));
  Session::Flush();
  return *mode;
}

#endif

/**
 * Run the data-layout migration BEFORE the startup mode and the
 * profile are chosen: it moves root-level profiles into profiles/ -
 * selecting or loading first ends up with an empty profile that later
 * overwrites the migrated one on exit (settings loss on first start
 * after an upgrade)
 */
static void
MigrateAndLoadSession() noexcept
{
  MigrateDataLayoutToSubdirs();
  Session::Load();
}

bool
WasStartupCancelledByUser() noexcept
{
  return startup_cancelled_by_user;
}

static bool
LoadProfile()
{
  if (!dlgStartupShowModal()) {
    LogString("LoadProfile: startup dialog was cancelled");
    startup_cancelled_by_user = true;
    return false;
  }

  /* again: the chosen profile may have brought its own data
     directory */
  Session::Load();
  Session::NoteAppVersion(XCSoar_Version);
  Profile::Load();
  if (!is_simulator()) {
    const auto plane = Profile::GetPath("PlanePath");
    const auto device = Profile::GetPath("DeviceFile");
    if (!Session::State().IsFlightGlider(plane, device))
      /* the ballast and crew of an unfinished flight belong to the
         glider it was flown in */
      Session::KeepOtherGliderFlight();

    Session::NoteFlightGlider(plane, device);
  }
#ifdef HAVE_TRACKING
  Profile::InitLiveTrack24DeviceID(Profile::map);
  Profile::InitLoctomeDeviceID(Profile::map);
#endif
  Profile::Use(Profile::map);

  Units::SetConfig(CommonInterface::GetUISettings().format.units);
  SetUserCoordinateFormat(CommonInterface::GetUISettings().format.coordinate_format);

  return true;
}

static void
AfterStartup()
{
  try {
    const auto lua_path = LocalPath(GetFileTypeDefaultDir(FileType::LUA));
    const AllocatedPath init_path = AllocatedPath::Build(lua_path, "init.lua");
    if (File::Exists(init_path))
      Lua::StartFile(init_path);
    else
      LogDebug("Optional {} not found", init_path.c_str());
  } catch (...) {
    LogError(std::current_exception(), "Lua init script failed");
  }

  if (is_simulator()) {
    InputEvents::processGlideComputer(GCE_STARTUP_SIMULATOR);
  } else {
    InputEvents::processGlideComputer(GCE_STARTUP_REAL);
  }

  auto &way_points = *data_components->waypoints;

  const auto defaultTask = LoadDefaultTask(CommonInterface::GetComputerSettings().task,
                                           &way_points);
  if (defaultTask) {
    {
      ScopeSuspendAllThreads suspend;
      defaultTask->CheckDuplicateWaypoints(way_points);
      way_points.Optimise();
    }

    backend_components->protected_task_manager->TaskCommit(*defaultTask);
  }

  const bool resumed = task_manager->Resume();
  // Return value intentionally unused; task will resume if available.
  (void)resumed;

#ifdef HAVE_HTTP
  if (net_components != nullptr &&
      backend_components != nullptr &&
      backend_components->protected_task_manager != nullptr)
    net_components->StartWeGlideDeclaredTask(
        backend_components->protected_task_manager->GetCommitSerial());
#endif


  InfoBoxManager::SetDirty();

  ForceCalculation();

#ifdef HAVE_HTTP
  if (net_components != nullptr && net_components->notam != nullptr &&
      data_components != nullptr && data_components->airspaces != nullptr) {
    try {
      const ScopeSuspendAllThreads suspend;
      const auto &basic = CommonInterface::Basic();
      if (net_components->notam->LoadCachedNOTAMsAndUpdate(
            *data_components->airspaces,
            basic.location_available ? basic.location : GeoPoint::Invalid()) &&
          data_components->terrain != nullptr) {
        SetAirspaceGroundLevels(*data_components->airspaces,
                                *data_components->terrain);
      }
    } catch (...) {
      LogError(std::current_exception());
    }
  }
#endif
}

void
MainWindow::LoadTerrain() noexcept
{
  SetTopWidget(nullptr);

  delete terrain_loader;
  terrain_loader = nullptr;

  if (const auto path = Profile::GetPath(ProfileKeys::MapFile);
      path != nullptr) {
    LogFormat("Loading terrain: %s", path.c_str());

    /* Quick synchronous validation: try opening the ZIP archive
       before launching the async loader to fail fast on missing or
       unreadable files. */
    try {
      ZipArchive test_archive{path};
    } catch (...) {
      LogFormat("Failed to open map file: %s", path.c_str());
      Message::AddMessage(_("Failed to open configured map file"));
      return;
    }

    terrain_loader = new AsyncTerrainOverviewLoader();

    terrain_loader_env = std::make_unique<PluggableOperationEnvironment>();
    auto *progress = new ProgressWidget(*terrain_loader_env,
                                        _("Loading Terrain File..."));
    SetTopWidget(progress);

    terrain_loader->Start(file_cache, path, *terrain_loader_env,
                          terrain_loader_notify);
  } else if (data_components->terrain) {
    /* the map file has been disabled - remove the terrain from all
       subsystems and dispose the object */

    const ScopeSuspendAllThreads suspend;
    DataGlobals::UnsetTerrain();

    /* this call is only necessary so the bottom widget that may have
       been cleared by UnsetTerrain() gets created again */
    DataGlobals::SetTerrain(nullptr);
  }
}

void
MainWindow::OnTerrainLoaded() noexcept
try {
  assert(terrain_loader != nullptr);

  std::unique_ptr<AsyncTerrainOverviewLoader> loader{std::exchange(terrain_loader, nullptr)};
  auto new_terrain = loader->Wait();
  loader.reset();

  SetTopWidget(nullptr);
  terrain_loader_env.reset();

  const ScopeSuspendAllThreads suspend;

  DataGlobals::UnsetTerrain();
  DataGlobals::SetTerrain(std::move(new_terrain));

  /* Dependents of the new terrain. Topography stays as loaded.
     Waypoints were usually read before the terrain was there. */
  if (data_components->terrain && data_components->waypoints)
    UpdateTerrainElevations(*data_components->waypoints,
                            *data_components->terrain);
  DataGlobals::UpdateHome(false);

  SetAirspaceGroundLevels(*data_components->airspaces,
                          *data_components->terrain);
#ifdef HAVE_DOWNLOAD_MANAGER
  RepositoryAutoUpdateTerrainIdle();
#endif
} catch (...) {
  SetTopWidget(nullptr);
  terrain_loader_env.reset();
  LogError(std::current_exception(), "LoadTerrain failed");
#ifdef HAVE_DOWNLOAD_MANAGER
  RepositoryAutoUpdateTerrainIdle();
#endif
}

/** Ask once when the file still says the aircraft was flying. */
static void
ConfirmSessionRestore() noexcept
{
  if (!Session::State().flying || is_simulator())
    return;

  /* No answer restores.  A crash restart should not wait on a tap. */
  const int answer = ShowTimedMessageBox(
    _("Unfinished flight detected. Restore flight settings?"),
    _("Flight"), MB_YESNO, std::chrono::seconds{5}, IDYES);
  if (answer == IDYES)
    return;

  Session::DeclineRestore();
}

static void
RestoreSessionComputer(GlidePolar &gp) noexcept
{
  const SessionState &state = Session::State();
  if (!state.flying || is_simulator())
    return;

  auto &settings = CommonInterface::SetComputerSettings();
  if (state.have_bugs)
    settings.polar.SetBugs(state.bugs);
  if (state.have_ballast)
    gp.SetBallastLitres(state.ballast_litres);
  if (state.have_crew)
    gp.SetCrewMass(state.crew_mass);

  if (state.have_qnh) {
    settings.pressure = AtmosphericPressure::HectoPascal(state.qnh_hpa);
    auto now = CommonInterface::Basic().clock;
    if (!now.IsDefined() || now.ToDuration().count() <= 0)
      now = TimeStamp{FloatDuration{1}};
    settings.pressure_available.Update(now);
  }

  if (state.have_max_temp)
    settings.forecast_temperature =
      Temperature::FromKelvin(state.max_temp_k);

  if (state.have_atc_reference)
    settings.poi.atc_reference = state.atc_reference;
  if (state.have_atc_declination)
    settings.poi.magnetic_declination =
      Angle::Degrees(state.atc_declination_deg);
}

static void
RestoreSessionGoto() noexcept
{
  const SessionState &state = Session::State();
  if (!state.flying || is_simulator() || !state.have_goto)
    return;

  if (!state.ShouldRestoreGoto() ||
      task_manager->GetMode() != TaskType::NONE) {
    Session::ClearGoto();
    return;
  }

  auto &waypoints = *data_components->waypoints;
  WaypointPtr wp;
  if (state.goto_id != 0) {
    wp = waypoints.LookupId(state.goto_id);
    /* Ids follow file order.  A moved point is a different waypoint. */
    if (wp != nullptr && state.have_goto_location &&
        wp->location.Distance(state.goto_location) > 100)
      wp = nullptr;
  }
  if (wp == nullptr && state.have_goto_location)
    wp = waypoints.LookupLocation(state.goto_location, 100);
  if (wp == nullptr && state.goto_name == "(goto)" &&
      state.have_goto_location) {
    const double elevation = state.have_goto_elevation
      ? state.goto_elevation
      : std::numeric_limits<double>::quiet_NaN();
    waypoints.AddTempPoint(state.goto_location, elevation, "(goto)");
    wp = waypoints.LookupName("(goto)");
  }

  if (wp == nullptr || !task_manager->DoGoto(std::move(wp)))
    Session::ClearGoto();
}

#ifdef HAVE_REPLAY_PATH
void
CommandLine::StartReplay() noexcept
{
  if (replay_path == nullptr || backend_components == nullptr ||
      backend_components->replay == nullptr)
    return;

  try {
    backend_components->replay->Start(Path(replay_path),
      CommonInterface::GetSystemSettings().devices[0]);
    backend_components->replay->SetTimeScale(replay_time_scale);
  } catch (...) {
    LogError(std::current_exception());
  }
}
#endif

/**
 * "Boots" up XCSoar
 * @param lpCmdLine Command line string
 * @return True if bootup successful, False otherwise
 */
bool
Startup(UI::Display &display)
{
  VerboseOperationEnvironment operation;
  operation.SetProgressRange(1024);

#ifdef HAVE_DOWNLOAD_MANAGER
  Net::DownloadManager::Initialise();
#endif

#ifdef __APPLE__
  InitializeAppleServices();
#endif

  // Creates the main window

  UI::TopWindowStyle style;
  if (CommandLine::full_screen)
    style.FullScreen();

  style.Resizable();

#ifdef SOFTWARE_ROTATE_DISPLAY
  style.InitialOrientation(Display::DetectInitialOrientation());
#endif

  MainWindow *const main_window = CommonInterface::main_window =
    new MainWindow(display);
  main_window->Create(SystemWindowSize(), style);
  if (!main_window->IsDefined())
    return false;

#ifdef __APPLE__
  /* inherit the system appearance; this must happen after the window
     exists, because on iOS the appearance is read from the window
     scene, and before anything builds a Look or shows the progress
     window */
  UpdateAppleDarkMode();
#endif

#ifdef ENABLE_OPENGL
  LogFmt("OpenGL: "
#ifdef HAVE_DYNAMIC_MULTI_DRAW_ARRAYS
         "mda={} "
#endif
         "npot={} stencil={:#x}",
#ifdef HAVE_DYNAMIC_MULTI_DRAW_ARRAYS
         GLExt::HaveMultiDrawElements(),
#endif
         OpenGL::texture_non_power_of_two,
         OpenGL::render_buffer_stencil);
#endif

#ifdef ANDROID
  /* mark the UI EventLoop as "running", which allows
     TopWindow::Pause() to submit the PAUSE command to the event
     queue; this works because the remaining code in this function may
     invoke modal dialogs, and its event loop will be able to process
     PAUSE even if TopWindow::RunEventLoop() is not yet invoked */
  main_window->BeginRunning();
  AtScopeExit(main_window) { main_window->EndRunning(); };
#endif

  CommonInterface::SetUISettings().SetDefaults();
  main_window->Initialise();

#ifdef ANDROID
  /* surfaceChanged may have reported insets before the event queue
     existed; ask again and apply them before the Fly/Simulator
     dialog is created */
  if (native_view != nullptr)
    native_view->ReportSize(Java::GetEnv());
  main_window->PublishSafeAreaInsets();
#endif

  MigrateAndLoadSession();

#ifdef SIMULATOR_AVAILABLE
  /* choose fly or simulator mode; the command line arguments
     "-simulator" and "-fly" win over the session file, and the
     prompt is shown only if neither has decided */
  if (!sim_set_in_cmd_line_flag) {
    switch (LoadStartupMode()) {
    case StartupMode::FLY:
      global_simulator_flag = false;
      break;

    case StartupMode::SIMULATOR:
      global_simulator_flag = true;
      break;

    case StartupMode::ASK:
    case StartupMode::COUNT:
      switch (dlgSimulatorPromptShowModal()) {
      case SPR_QUIT:
        startup_cancelled_by_user = true;
        return false;

      case SPR_FLY:
        global_simulator_flag = false;
        break;

      case SPR_SIMULATOR:
        global_simulator_flag = true;
        break;
      }

      break;
    }
  }
#endif

#ifdef ANDROID
  /* Start the foreground service only in fly mode; the service keeps
     XCSoar alive for IGC logging and safety warnings, neither of
     which applies in simulator mode. */
  if (!is_simulator()) {
    const auto env = Java::GetEnv();
    native_view->StartMyService(env);
  }
#endif

  CommonInterface::SetSystemSettings().SetDefaults();
  CommonInterface::SetComputerSettings().SetDefaults();
  CommonInterface::SetUIState().Clear();

  const auto &computer_settings = CommonInterface::GetComputerSettings();
  const auto &ui_settings = CommonInterface::GetUISettings();
  auto &live_blackboard = CommonInterface::GetLiveBlackboard();

  if (!LoadProfile())
    return false;

#ifdef __APPLE__
  /* now that there is a profile to save, arm the "save on suspend"
     hook; doing this any earlier could persist the still empty
     profile map */
  InitializeAppleBackgroundSave();
#endif

  /* Display type and Text size come from the profile.  The first
     MainWindow::Initialise() ran with defaults; apply profile layout
     now so post-profile startup UI (progress, orientation reload)
     uses e-paper / OEM text compensation.  Look fonts reload again at
     InitialiseConfigured(). */
  SetDisplayType(ui_settings.display.display_type);
  Layout::Initialise(main_window->GetDisplay(), main_window->GetSize(),
                     ui_settings.GetPercentScale(), ui_settings.custom_dpi,
                     ui_settings.viewing_distance);

  operation.SetText(_("Initialising"));

  /* create XCSoarData on the first start */
  CreateDataPath();

#ifdef KOBO
  ApplyKoboWifiAutoOn();
#endif

#ifdef ANDROID
  native_view->AcquireWakeLock(Java::GetEnv());
#endif

#ifdef HAVE_FULL_SCREEN_SETTING
  main_window->ApplyFullScreenSettings();
#endif

  Display::LoadOrientation(operation);
  main_window->CheckResize();

  {
    const PixelSize size = main_window->GetSize();
    const auto dpi = Display::GetDPI(display);
    LogFmt("Display: {}x{} dpi={},{} vdpi={} size={:.2f}x{:.2f}in "
           "small_screen={}",
           size.width, size.height, dpi.x, dpi.y, Layout::vdpi,
           dpi.x > 0 ? double(size.width) / dpi.x : 0.,
           dpi.y > 0 ? double(size.height) / dpi.y : 0.,
           Layout::small_screen);
#ifdef USE_WAYLAND
    const auto hardware = display.GetHardwareSize();
    const auto logical = display.GetSize();
    const auto output_mm = display.GetSizeMM();
    LogFmt("Monitor: {}x{} dpi={},{} {}x{}mm logical={}x{} scale={:.2f}",
           hardware.width, hardware.height, dpi.x, dpi.y,
           output_mm.width, output_mm.height,
           logical.width, logical.height,
           display.GetScale120() / (double)Wayland::SCALE_100);
#endif
  }

  /* Log device capabilities and features after initialization */
  LogFormat("Device capabilities: HasIOIOLib()=%s",
            HasIOIOLib() ? "yes" : "no");
  if (CommandLine::touch_input == CommandLine::TouchInput::Force)
    LogFormat("Touch input mode: forced on (see command line)");
  else if (CommandLine::touch_input == CommandLine::TouchInput::Disable)
    LogFormat("Touch input mode: forced off (see command line)");
#if !defined(NON_INTERACTIVE) && !defined(USE_X11)
  LogFormat("Device capabilities: HasPointer()=%s",
            HasPointer() ? "yes" : "no");
  LogFormat("Device capabilities: HasKeyboard()=%s",
            HasKeyboard() ? "yes" : "no");
  LogFormat("Device capabilities: HasTouchScreen()=%s",
            HasTouchScreen() ? "yes" : "no");
  LogFormat("Device capabilities: HasCursorKeys()=%s",
            HasCursorKeys() ? "yes" : "no");
#endif
  LogFormat("Device capabilities: HasColors()=%s",
            HasColors() ? "yes" : "no");
  LogFormat("Device capabilities: HasEPaper()=%s",
            HasEPaper() ? "yes" : "no");
  LogFormat("Device capabilities: IsDithered()=%s",
            IsDithered() ? "yes" : "no");
  if (const unsigned max_cpu_khz = GetMaxCPUFrequencyKHz();
      max_cpu_khz != 0)
    LogFormat("Device capabilities: max_cpu_freq=%u kHz", max_cpu_khz);
  else
    LogFormat("Device capabilities: max_cpu_freq=unknown");
  LogFormat("Device capabilities: IsSlowCPU()=%s",
            IsSlowCPU() ? "yes" : "no");

  main_window->InitialiseConfigured();

  file_cache = new FileCache(GetCachePath());

  data_components = new DataComponents();
  backend_components = new BackendComponents();

  /* Create storage manager and hand it a callback that marshals
     notifications to the UI thread via MainWindow::storage_notify_. */
  backend_components->storage_manager =
    std::make_unique<StorageManager>([main_window]{
      main_window->SendStorageNotification();
    });
  backend_components->storage_manager->StartMonitoring();
  main_window->InitialiseStorage();

  ReadLanguageFile();

  try {
    LogString("Loading input events file");
    InputEvents::readFile();
  } catch (...) {
    LogError(std::current_exception());
  }

  backend_components->igc_logger = std::make_unique<Logger>();
  backend_components->nmea_logger = std::make_unique<NMEALogger>();

  // Initialize DeviceBlackboard
  device_factory = new DeviceFactory{
    *asio_thread, *global_cares_channel,
#ifdef ANDROID
    *context, permission_manager,
    bluetooth_helper, ioio_helper, usb_serial_helper,
#endif
  };

  backend_components->devices = std::make_unique<MultipleDevices>(*backend_components->device_blackboard,
                                                                  backend_components->nmea_logger.get(),
                                                                  *device_factory);

  // Initialize main blackboard data
  task_events = new GlideComputerTaskEvents();
  task_manager = new TaskManager(computer_settings.task,
                                 *data_components->waypoints);
  task_manager->SetTaskEvents(*task_events);
  task_manager->Reset();

  backend_components->protected_task_manager =
    std::make_unique<ProtectedTaskManager>(*task_manager, computer_settings.task);
  backend_components->protected_task_manager->SetGotoPersistedHandler(
    [](unsigned id, const GeoPoint &location, bool has_elevation,
       double elevation, std::string_view name) noexcept {
      if (!is_simulator())
        Session::NoteGoto(id, location, has_elevation, elevation, name);
    });

  // Read the terrain file
  main_window->LoadTerrain();

  backend_components->glide_computer =
    std::make_unique<GlideComputer>(computer_settings,
                                    *data_components->waypoints,
                                    *data_components->airspaces,
                                    *backend_components->protected_task_manager,
                                    *task_events);
  backend_components->glide_computer->SetTerrain(data_components->terrain.get());
  backend_components->glide_computer->SetLogger(backend_components->igc_logger.get());
  backend_components->glide_computer->Initialise();
  backend_components->glide_computer->GetFlarmRange()
    .Load(LocalPath("flarm-range.txt"));

  backend_components->replay =
    std::make_unique<Replay>(*backend_components->device_blackboard,
                             backend_components->igc_logger.get(),
                             *backend_components->protected_task_manager);

#ifdef HAVE_REPLAY_PATH
  CommandLine::StartReplay();
#endif

  // Show unified Quick Guide dialog (warranty + guide pages)
  if (!dlgQuickGuideShowModal()) {
    startup_cancelled_by_user = true;
    return false;
  }

  GlidePolar &gp =
    CommonInterface::SetComputerSettings().polar.glide_polar_task;
  /* no polar until a plane profile or a device supplies one; a
     stand-in glider would be flown with silently */
  gp = GlidePolar::Invalid();
  gp.SetMC(computer_settings.task.task_mc);
  gp.SetBugs(computer_settings.polar.degradation_factor);
  gp.SetCrewMass(computer_settings.logger.crew_mass_template);
  PlaneGlue::FromProfile(CommonInterface::SetComputerSettings().plane,
                         Profile::map);
  const bool plane_polar_valid =
    PlaneGlue::Synchronize(computer_settings.plane,
                           CommonInterface::SetComputerSettings(), gp);
  ConfirmSessionRestore();
  RestoreSessionComputer(gp);
  if (!plane_polar_valid)
    /* a status message would be gone before the map is up; asked
       after the session question, which has a timeout */
    ShowMessageBox(_("The polar of this plane is invalid. "
                     "Check it in the plane setup."),
                   _("Polar"), MB_OK | MB_ICONWARNING);
  task_manager->SetGlidePolar(gp);

  // Read the topography file(s)
  data_components->topography = std::make_unique<TopographyStore>();
  {
    LogFormat("Loading topography");
    operation.SetText(_("Loading Topography File..."));
    LoadConfiguredTopography(*data_components->topography);
    operation.SetProgressPosition(256);
  }

  // Read the waypoint files
  LogFormat("Loading waypoints");
  {
    SubOperationEnvironment sub_env(operation, 256, 512);
    sub_env.SetText(_("Loading Waypoints..."));
    WaypointGlue::LoadWaypoints(*data_components->waypoints,
                                data_components->terrain.get(),
                                sub_env);
  }

  // Read and parse the airfield info file
  try {
    SubOperationEnvironment sub_env(operation, 512, 768);
    sub_env.SetText(_("Loading Airfield Details File..."));
    WaypointDetails::ReadFileFromProfile(*data_components->waypoints, sub_env);
  } catch (...) {
    LogError(std::current_exception());
  }

  // Set the home waypoint
  auto &settings = CommonInterface::SetComputerSettings();
  WaypointGlue::SetHome(*data_components->waypoints,
                        settings.poi, settings.team_code,
                        false);
  RestoreSessionGoto();
  Session::SetReady();
  ActionInterface::SetStartupLocation();

  // ReSynchronise the blackboards here since SetStartupLocation
  // touches them
  backend_components->device_blackboard->Merge();
  CommonInterface::ReadBlackboardBasic(backend_components->device_blackboard->Basic());

  // Scan for weather forecast
  LogString("RASP load");
  auto rasp = LoadConfiguredRasp();

#ifdef HAVE_HTTP
  auto skysight = std::make_shared<SkySightClient>(*Net::curl);
  DataGlobals::SetSkySight(skysight);
#endif

  // Reads the airspace files
  {
    SubOperationEnvironment sub_env(operation, 768, 1024);
    ReadAirspace(*data_components->airspaces,
                 computer_settings.pressure,
                 sub_env);
  }

  if (data_components->terrain)
    SetAirspaceGroundLevels(*data_components->airspaces,
                            *data_components->terrain);

  {
    const AircraftState aircraft_state =
      ToAircraftState(backend_components->device_blackboard->Basic(),
                      backend_components->device_blackboard->Calculated());
    ProtectedAirspaceWarningManager::ExclusiveLease lease(backend_components->glide_computer->GetAirspaceWarnings());
    lease->Reset(aircraft_state);
  }

#ifdef HAVE_NOAA
  noaa_store = new NOAAStore();
  noaa_store->LoadFromProfile();
#endif

#ifdef HAVE_VOLUME_CONTROLLER
  volume_controller->SetVolume(ui_settings.sound.master_volume);
#endif

  AudioVarioGlue::Initialise();
  AudioVarioGlue::Configure(ui_settings.sound.vario);

  // Start the device thread(s)
  if (backend_components->devices != nullptr) {
    operation.SetText(_("Starting devices"));
    devStartup(*backend_components->devices,
               CommonInterface::GetSystemSettings());
  }

/*
  -- Reset polar in case devices need the data
  GlidePolar::UpdatePolar(true, computer_settings);

  This should be done inside devStartup if it is really required
*/

  operation.SetText(_("Initialising display"));

  GlueMapWindow *map_window = main_window->GetMap();
  if (map_window != nullptr) {
    map_window->SetWaypoints(data_components->waypoints.get());
    map_window->SetObservations(data_components->observations.get());
    map_window->SetTask(backend_components->protected_task_manager.get());
    map_window->SetRoutePlanner(&backend_components->glide_computer->GetProtectedRoutePlanner());
    map_window->SetGlideComputer(backend_components->glide_computer.get());
    map_window->SetAirspaces(data_components->airspaces.get());

    map_window->SetTopography(data_components->topography.get());
    /* terrain is attached in OnTerrainLoaded(); setting it again
       stops the tile thread and waits for the current decode */
    map_window->SetRasp(rasp);

#ifdef HAVE_NOAA
    map_window->SetNOAAStore(noaa_store);
#endif

    /* show map at home waypoint until GPS fix becomes available */
    if (computer_settings.poi.home_location_available)
      map_window->SetLocation(computer_settings.poi.home_location);
  }

  // Finally ready to go.. all structures must be present before this.

  // Create the drawing thread
#ifndef ENABLE_OPENGL
  draw_thread = new DrawThread(*map_window);
  draw_thread->Start(true);
#endif

  // Show the infoboxes
  InfoBoxManager::Show();

  // Create the calculation thread
  CreateCalculationThread();

  glide_computer_events = new GlideComputerEvents();
  glide_computer_events->Reset();
  live_blackboard.AddListener(*glide_computer_events);

#ifdef HAVE_EDL
  edl_glue = new EDL::Glue();
  live_blackboard.AddListener(*edl_glue);
#endif

  all_monitors = new AllMonitors();

  if (!is_simulator() && computer_settings.logger.enable_flight_logger) {
    backend_components->flight_logger = std::make_unique<GlueFlightLogger>(live_blackboard);
    backend_components->flight_logger->SetPath(
      LogsDataSavePath("flights.log"));
  }

  if (computer_settings.logger.enable_nmea_logger)
    backend_components->nmea_logger->Enable();

  LogString("ProgramStarted");

  main_window->SetDefaultFocus();

#ifdef HAVE_HTTP
  net_components = new NetComponents(*asio_thread, *Net::curl,
                                     computer_settings.tracking,
                                     computer_settings.airspace.notam);
  if (net_components->notam != nullptr)
    InstallNOTAMMessageListener(*net_components->notam);
# ifdef HAVE_EDL
  if (edl_glue != nullptr && net_components->edl != nullptr)
    edl_glue->AttachDownloadGlue(*net_components->edl);
# endif
# ifdef HAVE_TRACKING
  if (net_components->tracking != nullptr && data_components != nullptr)
    net_components->tracking->SetObservations(
      data_components->observations.get());
# endif
  if (net_components->tim != nullptr && data_components != nullptr)
    net_components->tim->SetObservations(data_components->observations.get());
#endif

  assert(!global_running);
  global_running = true;

  /* Threads must run before AfterStartup() (NOTAM cache uses
     ScopeSuspendAllThreads, which needs a started calculation thread). */
  backend_components->merge_thread->Start();
  backend_components->calculation_thread->Start();

  AfterStartup();

  operation.Hide();

  main_window->FinishStartup();
  main_window->SchedulePageActionsUpdate();

#ifdef HAVE_DOWNLOAD_MANAGER
  StartRepositoryAutoUpdate();
  if (terrain_loader == nullptr)
    RepositoryAutoUpdateTerrainIdle();
#endif

  return true;
}

#ifdef HAVE_HTTP
static void
BeginShutdownNetComponents() noexcept
{
  if (net_components == nullptr)
    return;

  net_components->BeginShutdown();
  DeinitNOTAMMessageListener();
}

static void
DestroyNetComponents() noexcept
{
  delete net_components;
  net_components = nullptr;
}
#endif

void
SaveUserState() noexcept
{
  SaveFlarmColors();
  SaveFlarmMessaging();
  Profile::Save();
  Session::Flush();
}

void
Shutdown()
{
  VerboseOperationEnvironment operation;

  MainWindow *const main_window = CommonInterface::main_window;
  auto &live_blackboard = CommonInterface::GetLiveBlackboard();

  // Turn off all displays first to prevent UI operations from blocking
  global_running = false;

#ifdef __APPLE__
  /* stop saving on suspend before we start tearing down the state
     which SaveUserState() would touch */
  DeinitializeAppleBackgroundSave();
#endif

#ifdef HAVE_HTTP
  BeginShutdownNetComponents();
#endif

  // Show progress dialog
  operation.SetText(_("Shutdown, please wait..."));

  // Log shutdown information
  LogString("Entering shutdown...");

  main_window->BeginShutdown();

  Lua::StopAllBackground();

  // Stop logger and save igc file
  if (backend_components != nullptr && backend_components->igc_logger != nullptr) {
    operation.SetText(_("Shutdown, saving logs..."));

    try {
      backend_components->igc_logger->GUIStopLogger(CommonInterface::Basic(), true);
    } catch (...) {
      LogError(std::current_exception());
    }
  }

  delete all_monitors;
  all_monitors = nullptr;

  if (glide_computer_events != nullptr) {
    live_blackboard.RemoveListener(*glide_computer_events);
    delete glide_computer_events;
    glide_computer_events = nullptr;
  }

#ifdef HAVE_EDL
  if (edl_glue != nullptr) {
    edl_glue->DetachDownloadGlue();
    live_blackboard.RemoveListener(*edl_glue);
    delete edl_glue;
    edl_glue = nullptr;
  }
#endif

  // Save settings to profile
  operation.SetText(_("Shutdown, saving profile..."));
  SaveUserState();

  operation.SetText(_("Shutdown, please wait..."));

  // Close any device connections
  if (backend_components != nullptr && backend_components->devices != nullptr) {
    LogString("Stop devices");
    backend_components->devices->Close();
  }

  // Stop threads
  LogString("Stop threads");
#ifdef HAVE_DOWNLOAD_MANAGER
  Net::DownloadManager::BeginDeinitialise();
#endif
#ifndef ENABLE_OPENGL
  if (draw_thread != nullptr)
    draw_thread->BeginStop();
#endif

  if (backend_components != nullptr) {
    if (backend_components->calculation_thread)
      backend_components->calculation_thread->BeginStop();

    if (backend_components->merge_thread)
      backend_components->merge_thread->BeginStop();

    // Wait for the calculations thread to finish
    LogString("Waiting for calculation thread");

    if (backend_components->merge_thread && backend_components->merge_thread->IsDefined()) {
      backend_components->merge_thread->Join();
      backend_components->merge_thread.reset();
    }

    if (backend_components->calculation_thread && backend_components->calculation_thread->IsDefined()) {
      backend_components->calculation_thread->Join();
      backend_components->calculation_thread.reset();
    }

    if (backend_components->glide_computer)
      backend_components->glide_computer->GetFlarmRange().Close();
  }

  //  Wait for the drawing thread to finish
#ifndef ENABLE_OPENGL
  LogString("Waiting for draw thread");

  if (draw_thread != nullptr && draw_thread->IsDefined()) {
    draw_thread->Join();
    delete draw_thread;
    draw_thread = nullptr;
  }
#endif

  LogString("delete MapWindow");
  main_window->Deinitialise();

#ifdef HAVE_HTTP
  /* Release SkySight before HTTP/curl teardown so active tile requests cancel
     while the UI event loop is still alive. */
  DataGlobals::SetSkySight({});
#endif

  // Stop sound
  AudioVarioGlue::Deinitialise();

  // Save the task for the next time
  if (backend_components != nullptr && backend_components->protected_task_manager) {
    operation.SetText(_("Shutdown, saving task..."));
    LogString("Save default task");

    try {
      backend_components->protected_task_manager->TaskSaveDefault();
    } catch (...) {
      LogError(std::current_exception());
    }
  }

  operation.SetText(_("Shutdown, please wait..."));

  // Clear terrain database

  delete terrain_loader;
  terrain_loader = nullptr;

  if (backend_components != nullptr)
    backend_components->devices.reset();

  delete device_factory;
  device_factory = nullptr;

  if (backend_components != nullptr) {
    backend_components->nmea_logger.reset();

    if (backend_components->protected_task_manager) {
      backend_components->protected_task_manager->SetRoutePlanner(nullptr);
      backend_components->protected_task_manager.reset();
    }
  }

  delete task_manager;
  task_manager = nullptr;

#ifdef HAVE_NOAA
  delete noaa_store;
  noaa_store = nullptr;
#endif

#ifdef HAVE_DOWNLOAD_MANAGER
  Net::DownloadManager::Deinitialise();
#endif

  // Close the progress dialog
  LogString("Close Progress Dialog");
  operation.Hide();

  delete task_events;
  task_events = nullptr;

  // Destroy FlarmNet records
  DeinitTrafficGlobals();

  main_window->DeinitialiseStorage();

  if (backend_components != nullptr &&
      backend_components->storage_manager != nullptr)
    backend_components->storage_manager->StopMonitoring();

  delete backend_components;
  backend_components = nullptr;

  if (main_window != nullptr)
    if (GlueMapWindow *map = main_window->GetMap())
      map->SetObservations(nullptr);

  delete data_components;
  data_components = nullptr;

  delete file_cache;
  file_cache = nullptr;

#ifdef HAVE_HTTP
  DestroyNetComponents();
#endif

  LogString("Close Windows - main");
  main_window->Destroy();
  delete main_window;
  CommonInterface::main_window = nullptr;

  CloseLanguageFile();

  Display::RestoreOrientation();

#ifdef __APPLE__
  DeinitializeAppleServices();
#endif

  LogString("Finished shutdown");
}
