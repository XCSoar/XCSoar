// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Tracking/Features.hpp"
#include "net/http/Features.hpp"
#include "Weather/Features.hpp"

#include <memory>

struct TrackingSettings;
struct NOTAMSettings;
class EventLoop;
class CurlGlobal;
class TrackingGlue;
namespace TIM { class Glue; }
class NOTAMGlue;
#ifdef HAVE_EDL
namespace EDL { class DownloadGlue; }
#endif
class XCThermDownloadGlue;
#ifdef HAVE_WEATHER_OVERLAY
class RadarDownloadGlue;
class SatelliteDownloadGlue;
class WeGlideDownloadGlue;
#endif
namespace WeGlide { class DeclaredStartup; }
#ifdef HAVE_DOWNLOAD_MANAGER
class RaspDownloadGlue;
namespace Repository { class Service; }
#endif

/**
 * Singleton for global networking-related objects.
 *
 * Background HTTP/coroutine work uses Net::AsyncTask and is stopped via
 * BeginShutdown() (also used for Net::DownloadManager and EDL tiles).
 * Blocking modal downloads use ShowCoDialog() on the UI thread.
 */
struct NetComponents {
#ifdef HAVE_TRACKING
  const std::unique_ptr<TrackingGlue> tracking;
#endif

#ifdef HAVE_HTTP
  const std::unique_ptr<TIM::Glue> tim;
  const std::unique_ptr<NOTAMGlue> notam;
# ifdef HAVE_EDL
  const std::unique_ptr<EDL::DownloadGlue> edl;
# endif
  const std::unique_ptr<XCThermDownloadGlue> xctherm_download;
# ifdef HAVE_WEATHER_OVERLAY
  const std::unique_ptr<RadarDownloadGlue> opera_radar;
  const std::unique_ptr<SatelliteDownloadGlue> eumetview_satellite;
  const std::unique_ptr<WeGlideDownloadGlue> weglide_copilot;
# endif
  /** Declared-task download started from AfterStartup(). */
  std::unique_ptr<WeGlide::DeclaredStartup> weglide_declared;
#endif
#ifdef HAVE_DOWNLOAD_MANAGER
  const std::unique_ptr<Repository::Service> repository;
  const std::unique_ptr<RaspDownloadGlue> rasp_download;
#endif

  NetComponents(EventLoop &event_loop, CurlGlobal &curl,
                const TrackingSettings &tracking_settings,
                const NOTAMSettings &notam_settings);
  ~NetComponents() noexcept;

  /** Cancel downloads and background network tasks before UI teardown. */
  void BeginShutdown() noexcept;

#ifdef HAVE_HTTP
  /**
   * When WeGlide download-on-startup is on and the pilot is signed
   * in, fetch the declared task. @p commit_serial is the task
   * manager's commit count after the local task was loaded.
   */
  void StartWeGlideDeclaredTask(unsigned commit_serial) noexcept;
#endif

  NetComponents(const NetComponents &) = delete;
  NetComponents &operator=(const NetComponents &) = delete;
};
