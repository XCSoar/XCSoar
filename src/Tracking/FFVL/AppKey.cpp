// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "AppKey.hpp"

namespace FFVL {

/* The FFVL has not issued a production key for the public open-source
   build — and has explicitly asked that the key not be shared in a
   public repository.  It is therefore deliberately NOT committed
   here; it stays empty and nothing is uploaded (GetAppKey() returns
   an empty key, and the Glue skips the request).  Builds that are
   meant to talk to the FFVL production server must inject the key at
   compile time, e.g.  -DFFVL_APP_KEY=\"...\"  — never commit it.
   See https://github.com/XCSoar/XCSoar/issues/3621. */
#ifndef FFVL_APP_KEY
#define FFVL_APP_KEY ""
#endif

static constexpr std::string_view APP_KEY = FFVL_APP_KEY;

std::string_view
GetAppKey() noexcept
{
  return APP_KEY;
}

} // namespace FFVL
