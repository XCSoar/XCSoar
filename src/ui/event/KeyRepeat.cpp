// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "KeyRepeat.hpp"

#include "util/TrivialArray.hxx"

#include <algorithm>

namespace UI {

/**
 * The keys held down.  Any more than this are not recognised as held.
 */
static TrivialArray<unsigned, 16> held_keys;

static bool repeat = false;

void
UpdateKeyRepeat(unsigned key_code, bool down) noexcept
{
  const auto i = std::find(held_keys.begin(), held_keys.end(), key_code);
  const bool held = i != held_keys.end();

  repeat = down && held;

  if (down && !held)
    held_keys.checked_append(key_code);
  else if (!down && held)
    held_keys.quick_remove(std::distance(held_keys.begin(), i));
}

bool
IsKeyRepeat() noexcept
{
  return repeat;
}

} // namespace UI
