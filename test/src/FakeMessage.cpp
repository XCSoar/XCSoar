// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Message.hpp"

#include <stdio.h>
#include <stdlib.h>

void
Message::AddMessage(const char *text,
                    [[maybe_unused]] const char *data) noexcept
{
  // tests run by testall.pl stay quiet
  if (getenv("HARNESS_ACTIVE") == nullptr)
    fprintf(stderr, "%s\n", text);
}
