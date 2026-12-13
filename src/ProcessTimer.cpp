// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ProcessTimer.hpp"
#include "Interface.hpp"
#include "ActionInterface.hpp"
#include "Input/InputQueue.hpp"
#include "Input/InputEvents.hpp"
#include "Device/MultipleDevices.hpp"
#include "Blackboard/DeviceBlackboard.hpp"
#include "time/PeriodClock.hpp"
#include "time/RoughTime.hpp"
#include "MainWindow.hpp"
#include "Message.hpp"
#include "PopupMessage.hpp"
#include "Dialogs/Message.hpp"
#include "Language/Language.hpp"
#include "Simulator.hpp"
#include "Replay/Replay.hpp"
#include "InfoBoxes/InfoBoxManager.hpp"
#include "Task/ProtectedTaskManager.hpp"
#include "Engine/Task/TaskManager.hpp"
#include "BallastDumpManager.hpp"
#include "Operation/Operation.hpp"
#include "Tracking/TrackingGlue.hpp"
#include "net/client/tim/Glue.hpp"
#include "ui/event/Idle.hpp"
#include "Components.hpp"
#include "NetComponents.hpp"
#include "BackendComponents.hpp"
#include "LogFile.hpp"
#include "Session/SessionState.hpp"
#include "Profile/Profile.hpp"
#include "Engine/Task/TaskType.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

#ifdef HAVE_HTTP
#include "NOTAM/NOTAMGlue.hpp"
#endif

#ifdef __APPLE__
#include "Apple/DarkMode.hpp"
#endif

static void
MessageProcessTimer() noexcept
{
  // don't display messages if airspace warning dialog is active
  if (CommonInterface::main_window->popup != nullptr &&
      CommonInterface::main_window->popup->Render())
    // turn screen on if blanked and receive a new message
    ResetUserIdle();
}

/**
 * Sets the system time to GPS time if not yet done and
 * defined in settings
 */
static void
SystemClockTimer() noexcept
{
#ifdef _WIN32
  const NMEAInfo &basic = CommonInterface::Basic();

  // as soon as we get a fix for the first time, set the
  // system clock to the GPS time.
  static bool sysTimeInitialised = false;

  if (basic.alive &&
      CommonInterface::GetComputerSettings().set_system_time_from_gps
      && basic.gps.real
      /* assume that we only have a valid date and time when we have a
         full GPS fix */
      && basic.location_available
      && !sysTimeInitialised) {
    SYSTEMTIME sysTime;
    ::GetSystemTime(&sysTime);

    sysTime.wYear = (unsigned short)basic.date_time_utc.year;
    sysTime.wMonth = (unsigned short)basic.date_time_utc.month;
    sysTime.wDay = (unsigned short)basic.date_time_utc.day;
    sysTime.wHour = (unsigned short)basic.date_time_utc.hour;
    sysTime.wMinute = (unsigned short)basic.date_time_utc.minute;
    sysTime.wSecond = (unsigned short)basic.date_time_utc.second;
    sysTime.wMilliseconds = 0;
    ::SetSystemTime(&sysTime);

    sysTimeInitialised =true;
  } else if (!basic.alive)
    /* set system clock again after a device reconnect; the new device
       may have a better GPS time */
    sysTimeInitialised = false;
#else
  // XXX
#endif
}

static void
SystemProcessTimer() noexcept
{
  SystemClockTimer();
}

static void
BlackboardProcessTimer() noexcept
{
  backend_components->device_blackboard->ExpireWallClock();
  XCSoarInterface::ExchangeBlackboard();
}

static void
BallastDumpProcessTimer() noexcept
{
  ComputerSettings &settings_computer =
    CommonInterface::SetComputerSettings();

  GlidePolar &glide_polar = settings_computer.polar.glide_polar_task;

  static BallastDumpManager ballast_manager;

  // Start/Stop the BallastDumpManager
  ballast_manager.SetEnabled(settings_computer.polar.ballast_timer_active);

  // If the BallastDumpManager is not enabled we must not call Update()
  if (!ballast_manager.IsEnabled())
    return;

  if (!ballast_manager.Update(glide_polar, settings_computer.plane.dump_time))
    // Plane is dry now -> disable ballast_timer
    settings_computer.polar.ballast_timer_active = false;

  /* Each dump step is the crash copy of the remaining ballast.
     The 30s flush below is too slow for that. */
  Session::NotePolar(glide_polar.GetBallastLitres(),
                     glide_polar.GetCrewMass(),
                     settings_computer.polar.bugs);
  Session::Flush();

  if (backend_components->protected_task_manager != nullptr)
    backend_components->protected_task_manager->SetGlidePolar(glide_polar);
}

static void
ProcessAutoBugs() noexcept
{
  /**
   * Increase the bugs value every hour.
   */
  static constexpr FloatDuration interval = std::chrono::hours{1};

  /**
   * Decrement the bugs setting by 1%.
   */
  static constexpr double decrement(0.01);

  /**
   * Don't go below this bugs setting.
   */
  static constexpr double min_bugs(0.7);

  /**
   * The time stamp (from FlyingState::flight_time) when we last
   * increased the bugs value automatically.
   */
  static FloatDuration last_auto_bugs;

  const FlyingState &flight = CommonInterface::Calculated().flight;
  const PolarSettings &polar = CommonInterface::GetComputerSettings().polar;

  if (!flight.flying)
    /* reset when not flying */
    last_auto_bugs = {};
  else if (!polar.auto_bugs)
    /* feature is disabled */
    last_auto_bugs = flight.flight_time;
  else if (flight.flight_time >= last_auto_bugs + interval &&
           polar.bugs > min_bugs) {
    last_auto_bugs = flight.flight_time;
    ActionInterface::SetBugs(std::max(polar.bugs - decrement, min_bugs));
  }
}

/**
 * Keep the UTC offset up to date, unless the user has configured it
 * manually.  This picks up daylight saving time transitions, and time
 * zone changes while travelling.
 */
static void
UTCOffsetProcessTimer() noexcept
{
  const auto &settings = CommonInterface::GetComputerSettings();
  if (settings.local_time_source == LocalTimeSource::MANUAL_UTC_OFFSET)
    return;

  /* calculating the UTC offset is cheap, but there is no point in
     doing it on every timer tick */
  static PeriodClock clock;
  if (!clock.CheckUpdate(std::chrono::seconds(30)))
    return;

  if (const auto utc_offset = settings.GetCurrentUTCOffset();
      utc_offset != settings.utc_offset)
    CommonInterface::SetComputerSettings().utc_offset = utc_offset;
}

static void
SessionProcessTimer() noexcept
{
  /* Simulator must not rewrite the saved flight.  The next Fly
     start still asks, and still has the Goto from before. */
  if (!Session::IsReady() || is_simulator())
    return;

  Session::NoteFlightGlider(Profile::GetPath("PlanePath"),
                            Profile::GetPath("DeviceFile"));

  const auto &settings = CommonInterface::GetComputerSettings();
  const auto &polar = settings.polar;
  const bool flying = CommonInterface::Calculated().flight.flying;
  if (Session::State().NoteFlying(
        flying,
        polar.glide_polar_task.GetBallastLitres(),
        polar.glide_polar_task.GetCrewMass(),
        polar.bugs))
    Session::Flush();

  /* QNH only once it has been set.  The startup default is not known,
     so automatic QNH can still run. */
  if (settings.pressure_available)
    Session::NoteQNH(settings.pressure.GetHectoPascal());
  Session::NoteMaxTemp(settings.forecast_temperature.ToKelvin());

  if (backend_components->protected_task_manager != nullptr) {
    const ProtectedTaskManager::Lease
      lease{*backend_components->protected_task_manager};
    /* Abort keeps the Goto task.  Resume() puts that mode back. */
    const auto mode = lease->GetMode();
    if (mode != TaskType::GOTO && mode != TaskType::ABORT &&
        Session::State().have_goto)
      Session::ClearGoto();
  }

  static PeriodClock clock;
  if (!Session::State().modified)
    return;

  if (clock.IsDefined() && clock.Elapsed() < std::chrono::seconds(30))
    return;

  clock.Update();
  Session::Flush();
}

static void
SettingsProcessTimer() noexcept
{
  UTCOffsetProcessTimer();
  BallastDumpProcessTimer();
  ProcessAutoBugs();
  SessionProcessTimer();
}

#ifdef __APPLE__

/**
 * Follows the operating system's appearance setting, which macOS and
 * iOS may switch at any time, e.g. on their sunset-to-sunrise
 * schedule.  Neither sends the application an event our event loop
 * could see, so the setting has to be polled; this is only necessary
 * while the user has asked us to follow it.
 */
static void
DarkModeProcessTimer() noexcept
{
  if (CommonInterface::GetUISettings().dark_mode !=
      UISettings::DarkMode::AUTO)
    return;

  if (UpdateAppleDarkMode())
    CommonInterface::main_window->ReinitialiseLook();
}

#endif

/**
 * Warn once, 30 seconds after the start, when there is still no glide
 * polar and no plane provides one: final glide and speed to fly are
 * off then.  A vario that sends its polar on connecting has had time
 * by then; a plane with a broken polar was reported at startup.
 */
static void
NoPolarProcessTimer() noexcept
{
  static PeriodClock since_start;
  static bool done = false;

  if (done)
    return;

  if (!since_start.IsDefined()) {
    since_start.Update();
    return;
  }

  if (since_start.Elapsed() < std::chrono::seconds(30))
    return;

  /* before the message box, whose modal loop runs this timer again */
  done = true;

  const auto &settings = CommonInterface::GetComputerSettings();
  if (settings.polar.glide_polar_task.IsValid() ||
      settings.plane.polar_shape.reference_mass > 0)
    return;

  const char *message = _("No polar is set up, so final glide and speed "
                          "to fly are off. Set up a plane.");
  if (CommonInterface::Calculated().flight.flying)
    /* do not block the map in flight, e.g. after a restart */
    Message::AddMessage(message);
  else
    ShowMessageBox(message, _("Polar"), MB_OK | MB_ICONWARNING);
}

static void
CommonProcessTimer() noexcept
{
  BlackboardProcessTimer();

  SettingsProcessTimer();

#ifdef __APPLE__
  DarkModeProcessTimer();
#endif

  InfoBoxManager::ProcessTimer();
  InputEvents::ProcessTimer();

  MessageProcessTimer();
  SystemProcessTimer();
  NoPolarProcessTimer();
}

static void
ConnectionProcessTimer() noexcept
{
  if (backend_components->devices == nullptr)
    return;

  static bool connected_last = false;
  static bool location_last = false;
  static bool wait_connect = false;

  const NMEAInfo &basic = CommonInterface::Basic();

  const bool connected_now = basic.alive,
    location_now = basic.location_available;
  if (connected_now) {
    if (location_now) {
      wait_connect = false;
    } else if (!connected_last || location_last) {
      // waiting for lock first time
      InputEvents::processGlideComputer(GCE_GPS_FIX_WAIT);
    }
  } else if (!connected_last) {
    if (!wait_connect) {
      // gps is waiting for connection first time
      wait_connect = true;
      InputEvents::processGlideComputer(GCE_GPS_CONNECTION_WAIT);
    }
  }

  connected_last = connected_now;
  location_last = location_now;

  /* this OperationEnvironment instance must be persistent, because
     DeviceDescriptor::Open() is asynchronous */
  static QuietOperationEnvironment env;
  backend_components->devices->AutoReopen(env);
}

void
ProcessTimer() noexcept
{
  CommonProcessTimer();

  if (!is_simulator()) {
    // now check GPS status
    if (backend_components->devices != nullptr)
      backend_components->devices->Tick();

    // also service replay logger
    if (backend_components->replay && backend_components->replay->IsActive()) {
      if (CommonInterface::MovementDetected())
        backend_components->replay->Stop();
    }

    ConnectionProcessTimer();
  } else {
    static PeriodClock m_clock;

    if (backend_components->replay && backend_components->replay->IsActive()) {
      m_clock.Update();
    } else if (m_clock.Elapsed() >= std::chrono::seconds(1)) {
      m_clock.Update();
      backend_components->device_blackboard->ProcessSimulation();
    } else if (!m_clock.IsDefined())
      m_clock.Update();
  }

  if (net_components != nullptr) {
#ifdef HAVE_TRACKING
    if (net_components->tracking) {
      const ComputerSettings &computer = CommonInterface::GetComputerSettings();
      TrackingSettings tracking = computer.tracking;
      /* when the pilot has not named the vehicle, LiveTrack24 and
         Loctome show the registration, or else the glider type */
      const char *const default_vehicle_name =
        computer.plane.registration.empty()
        ? computer.plane.type.c_str()
        : computer.plane.registration.c_str();
      if (tracking.livetrack24.vehicle_name.empty())
        tracking.livetrack24.vehicle_name = default_vehicle_name;
      if (tracking.loctome.vehicle_name.empty())
        tracking.loctome.vehicle_name = default_vehicle_name;

      net_components->tracking->SetSettings(tracking);
      net_components->tracking->OnTimer(CommonInterface::Basic(), CommonInterface::Calculated());
    }
#endif

#ifdef HAVE_HTTP
    if (net_components->tim != nullptr &&
        CommonInterface::GetComputerSettings().weather.enable_tim)
      net_components->tim->OnTimer(CommonInterface::Basic());

    const NMEAInfo &basic = CommonInterface::Basic();
    if (net_components->notam != nullptr) {
      const auto &notam_settings =
        CommonInterface::GetComputerSettings().airspace.notam;
      net_components->notam->SetSettings(notam_settings);
      if (notam_settings.enabled && basic.location_available) {
        const auto current_time_utc =
          basic.time_available && basic.date_time_utc.IsDatePlausible()
            ? basic.date_time_utc.ToTimePoint()
            : std::chrono::system_clock::now();
        try {
          net_components->notam->OnTimer(basic.location, current_time_utc);
        } catch (const std::exception &e) {
          LogFmt("NOTAM: OnTimer failed: {}", e.what());
        } catch (...) {
          LogFmt("NOTAM: OnTimer failed");
        }
      }
    }
#endif
  }
}
