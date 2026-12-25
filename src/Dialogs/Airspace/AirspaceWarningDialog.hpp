// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

class ProtectedAirspaceWarningManager;

/**
 * @param automatic the dialog was not opened by the pilot: the first
 * Enter only highlights ACK, and the dialog closes itself when there
 * is no active warning left
 */
void
dlgAirspaceWarningsShowModal(ProtectedAirspaceWarningManager &_warnings,
                             bool automatic=false);

bool
dlgAirspaceWarningVisible();
