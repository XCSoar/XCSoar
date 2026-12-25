// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "KeyRepeat.hpp"

#include "util/TrivialArray.hxx"

#include <algorithm>

namespace UI {

struct HeldKey {
  unsigned key_code;

  /**
   * Was DisownHeldKeys() called since the key was pressed?
   */
  bool foreign;
};

/**
 * The keys held down.  Any more than this are not recognised as held.
 */
static TrivialArray<HeldKey, 16> held_keys;

static bool repeat = false, foreign = false;

void
UpdateKeyRepeat(unsigned key_code, bool down) noexcept
{
  const auto i = std::find_if(held_keys.begin(), held_keys.end(),
                              [key_code](const HeldKey &k){
                                return k.key_code == key_code;
                              });
  const bool held = i != held_keys.end();

  repeat = down && held;
  foreign = repeat && i->foreign;

  if (down && !held)
    held_keys.checked_append({key_code, false});
  else if (!down && held)
    held_keys.quick_remove(std::distance(held_keys.begin(), i));
}

bool
IsKeyRepeat() noexcept
{
  return repeat;
}

void
DisownHeldKeys() noexcept
{
  for (auto &i : held_keys)
    i.foreign = true;
}

bool
IsForeignKeyRepeat() noexcept
{
  return foreign;
}

} // namespace UI
