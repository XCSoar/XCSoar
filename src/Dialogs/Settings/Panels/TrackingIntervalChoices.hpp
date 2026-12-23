// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

class RowFormWidget;

/**
 * @param min_seconds choices below this are not offered (some
 * services, e.g. FFVL, rate-limit below a minimum interval)
 */
void
AddTrackingIntervalRow(RowFormWidget &form, unsigned value,
                       unsigned min_seconds=1) noexcept;
