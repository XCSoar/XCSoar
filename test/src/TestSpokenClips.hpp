// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

static constexpr unsigned N_FLARM_SPOKEN_ALERT = 14 + 4 + 8 + 5;
void TestFlarmSpokenAlert();

static constexpr unsigned N_SPOKEN_AIRSPACE_ALERT = 6;
void TestSpokenAirspaceAlert();

static constexpr unsigned N_SPOKEN_VERTICAL_SPEED = 17;
void TestSpokenVerticalSpeed();
