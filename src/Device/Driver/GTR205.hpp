// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

/*
 * Driver for the Garmin GTR 205 COM radio "$PGRMC" sentence set.
 *
 * Protocol specification: Garmin GTR 205x Installation Manual
 * 190-02766-21, section 8.2
 * (https://static.garmin.com/pumac/190-02766-21_03.pdf); the same
 * "$PGRMC" format is spoken over BLE by SD-Link adapters
 * (https://sdlink.de/en/developer/#integration, MIT-licensed test
 * vectors).
 */

#pragma once

extern const struct DeviceRegister gtr205_driver;
