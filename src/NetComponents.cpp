// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "NetComponents.hpp"
#ifdef HAVE_TRACKING
#include "Tracking/TrackingGlue.hpp"
#endif
#ifdef HAVE_HTTP
#include "net/client/tim/Glue.hpp"
#include "NOTAM/NOTAMGlue.hpp"
#include "net/http/DownloadManager.hpp"
#ifdef HAVE_EDL
#include "Weather/EDL/DownloadGlue.hpp"
#endif
#endif
#ifdef HAVE_DOWNLOAD_MANAGER
#include "Repository/Service.hpp"
#include "Weather/Rasp/DownloadGlue.hpp"
#include "Repository/Glue.hpp"
#endif
#ifdef HAVE_HTTP
#include "Weather/xctherm/XCThermDownloadGlue.hpp"
#ifdef HAVE_WEATHER_OVERLAY
#include "Weather/OPERA/RadarPageOverlay.hpp"
#include "Weather/EUMETView/SatellitePageOverlay.hpp"
#include "Weather/WeGlide/PageOverlay.hpp"
#endif
#include "DataGlobals.hpp"
#include "Weather/SkySight/SkySightClient.hpp"
#include "Weather/WeGlide/DeclaredStartup.hpp"
#endif

NetComponents::NetComponents(EventLoop &event_loop, CurlGlobal &curl,
                             const TrackingSettings &tracking_settings,
                             const NOTAMSettings &notam_settings)
#ifdef HAVE_TRACKING
  :tracking(new TrackingGlue(event_loop, curl))
#endif
#ifdef HAVE_HTTP
# ifdef HAVE_TRACKING
  ,tim(new TIM::Glue(curl)),
   notam(new NOTAMGlue(notam_settings, curl))
# else
  :tim(new TIM::Glue(curl)),
   notam(new NOTAMGlue(notam_settings, curl))
# endif
# ifdef HAVE_EDL
  ,edl(new EDL::DownloadGlue(curl))
# endif
  ,xctherm_download(new XCThermDownloadGlue(curl))
# ifdef HAVE_WEATHER_OVERLAY
  ,opera_radar(new RadarDownloadGlue(curl))
  ,eumetview_satellite(new SatelliteDownloadGlue(curl))
  ,weglide_copilot(new WeGlideDownloadGlue(curl))
# endif
#endif
#ifdef HAVE_DOWNLOAD_MANAGER
  ,repository(new Repository::Service()),
   rasp_download(new RaspDownloadGlue())
#endif
{
#ifdef HAVE_DOWNLOAD_MANAGER
  if (rasp_download != nullptr)
    rasp_download->Initialise();
#endif
#ifdef HAVE_TRACKING
  tracking->SetSettings(tracking_settings);
#else
  (void)tracking_settings;
  (void)event_loop;
#endif
#ifdef HAVE_HTTP
  weglide_declared = std::make_unique<WeGlide::DeclaredStartup>(curl);
#endif
#ifndef HAVE_HTTP
  (void)notam_settings;
#endif
#if !defined(HAVE_TRACKING) && !defined(HAVE_HTTP)
  (void)curl;
#endif
}

NetComponents::~NetComponents() noexcept = default;

void
NetComponents::BeginShutdown() noexcept
{
#ifdef HAVE_DOWNLOAD_MANAGER
  RepositoryAutoUpdateShutdown();
  if (repository != nullptr)
    repository->BeginShutdown();

  Net::DownloadManager::BeginDeinitialise();
#endif

#ifdef HAVE_TRACKING
  if (tracking != nullptr)
    tracking->BeginShutdown();
#endif

#ifdef HAVE_HTTP
  if (weglide_declared != nullptr)
    weglide_declared->BeginShutdown();

  if (tim != nullptr)
    tim->BeginShutdown();

# ifdef HAVE_EDL
  if (edl != nullptr)
    edl->BeginShutdown();
# endif

  if (xctherm_download != nullptr)
    xctherm_download->BeginShutdown();

# ifdef HAVE_WEATHER_OVERLAY
  if (opera_radar != nullptr)
    opera_radar->BeginShutdown();

  if (eumetview_satellite != nullptr)
    eumetview_satellite->BeginShutdown();

  if (weglide_copilot != nullptr)
    weglide_copilot->BeginShutdown();
# endif

#ifdef HAVE_DOWNLOAD_MANAGER
  if (rasp_download != nullptr)
    rasp_download->BeginShutdown();
#endif

  if (notam != nullptr)
    notam->BeginShutdown();

  if (const auto skysight = DataGlobals::GetSkySight();
      skysight != nullptr)
    skysight->BeginShutdown();
#endif
}

#ifdef HAVE_HTTP
void
NetComponents::StartWeGlideDeclaredTask(unsigned commit_serial) noexcept
{
  if (weglide_declared != nullptr)
    weglide_declared->Start(commit_serial);
}
#endif
