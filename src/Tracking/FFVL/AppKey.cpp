// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "AppKey.hpp"

namespace FFVL {

/* Empty until the FFVL issues a production key for XCSoar.
   Request one via opendata@ffvl.fr, referencing
   https://github.com/XCSoar/XCSoar/issues/3621 — until then,
   nothing is uploaded (GetAppKey() returns an empty key, which
   the server rejects). */
static constexpr std::string_view APP_KEY = "";

std::string_view
GetAppKey() noexcept
{
  return APP_KEY;
}

} // namespace FFVL
