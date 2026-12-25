// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "ui/event/KeyRepeat.hpp"
#include "TestUtil.hpp"

using namespace UI;

static bool
Press(unsigned key_code) noexcept
{
  UpdateKeyRepeat(key_code, true);
  return IsKeyRepeat();
}

static void
Release(unsigned key_code) noexcept
{
  UpdateKeyRepeat(key_code, false);
}

int main()
{
  plan_tests(13);

  constexpr unsigned A = 1, B = 2;

  ok1(!IsKeyRepeat());

  /* held */
  ok1(!Press(A));
  ok1(Press(A));
  ok1(Press(A));

  /* released and pressed again */
  Release(A);
  ok1(!Press(A));

  /* another key while the first one is held; its release does not
     make the next press a repeat */
  ok1(!Press(B));
  Release(A);
  ok1(Press(B));
  Release(B);
  ok1(!Press(B));
  Release(B);
  ok1(!Press(A));

  /* another key is pressed and released while the first one is held */
  ok1(!Press(B));
  Release(B);
  ok1(Press(A));
  Release(A);
  ok1(!Press(A));

  /* the release alone is no repeat */
  Release(A);
  ok1(!IsKeyRepeat());

  return exit_status();
}
