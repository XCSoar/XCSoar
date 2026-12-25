// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

/**
 * Connect this device to a SkySight account.
 *
 * Shows the user code and the approval link until the pilot approves,
 * denies, or closes the dialog.  The granted tokens are stored in the
 * profile.
 *
 * @return true when tokens were stored
 */
bool
RunSkySightDeviceSignIn() noexcept;
