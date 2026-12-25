// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

namespace UI {

/**
 * Note a key event before it is handled.  Called by the event loops,
 * including the one of modal dialogs, so that a key which was pressed
 * before a dialog opened is still known to be held in there.
 *
 * Call only from the UI thread.
 */
void
UpdateKeyRepeat(unsigned key_code, bool down) noexcept;

/**
 * Is the key press being handled a repeat of a key that is held down?
 * Use this to ignore a held key where only a new press may act.
 */
[[gnu::pure]]
bool
IsKeyRepeat() noexcept;

} // namespace UI
