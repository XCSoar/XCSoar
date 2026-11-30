// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "time/BrokenDate.hpp"

#include <cstdint>
#include <string>
#include <string_view>

/**
 * Settings for the WeGlide access for following tasks:
 * - Uploading IGC files to the server
 * - Get the active task from server
 */
struct WeGlideSettings {
  /**
   * Enable the general communication to the WeGlide server
   */
  bool enabled;

  /**
   * Automatic upload IGC file to WeGlide server after downloading an IGC file
   * from logger/
   */
  bool automatic_upload;

  /**
   * Download the declared task after startup and use it as the
   * active task. The task file stored on this device is kept.
   */
  bool download_declared;

  /**
   * When XCSoar starts, declare the active task to each logger once
   * that logger is connected and has a GPS fix.
   */
  bool declare_logger;

  /**
   * The WeGlide API root. Every request URL is this plus a path.
   * https://api.weglide.org/docs
   */
  static constexpr char default_url[] = "https://api.weglide.org/v1";

  /** #default_url plus @p path, which starts with '/'. */
  [[nodiscard]] static std::string
  Url(std::string_view path)
  {
    std::string url{default_url};
    url.append(path);
    return url;
  }
  static constexpr char gliderlist_uri[] = "https://raw.githubusercontent.com/"
    "weglide/GliderList/master/gliderlist.csv";

  uint32_t pilot_id;
  BrokenDate pilot_birthdate;

  /**
   * True when WeGlide is enabled and upload credentials are set.
   */
  [[nodiscard]] [[gnu::pure]]
  constexpr bool IsConfigured() const noexcept {
    return enabled && pilot_id != 0 && pilot_birthdate.IsPlausible();
  }

  void SetDefaults() noexcept {
    pilot_id = 0;
    pilot_birthdate.Clear();

    enabled = false;
    automatic_upload = true; // after enabling WeGlide!
    download_declared = false;
    declare_logger = false;
  }
};
