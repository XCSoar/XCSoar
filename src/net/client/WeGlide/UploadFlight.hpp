// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "co/Task.hxx"

#include <boost/json/fwd.hpp>

#include <cstdint>
#include <string_view>

class Path;
class CurlGlobal;
class ProgressListener;

namespace WeGlide {

/**
 * Upload an IGC file. The bearer token identifies the pilot; the
 * legacy user_id/date_of_birth credentials no longer exist.
 */
Co::Task<boost::json::value>
UploadFlight(CurlGlobal &curl,
             uint_least32_t glider_type,
             Path igc_path,
             ProgressListener &progress,
             std::string_view access_token);

} // namespace WeGlide
