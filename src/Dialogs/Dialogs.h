// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <memory>
#include <optional>

class Widget;
namespace UI { class SingleWindow; }

void dlgBasicSettingsShowModal();

void dlgChecklistShowModal();

/**
 * Called from #SettingsLeave when the checklist file path in Site Files
 * was saved so the next checklist open uses the new profile entry.
 */
void dlgChecklistNotifySiteFileChanged() noexcept;
void dlgConfigurationShowModal();

/** Open Configuration on an existing menu page. */
void dlgConfigurationShowPage(std::unique_ptr<Widget> (*page)());
void dlgConfigFontsShowModal();

void ShowWindSettingsDialog();

/** The tabs of the status dialog, in their order. */
enum class StatusPage {
  FLIGHT,
  SYSTEM,
  TASK,
  RULES,
  TIMES,
  CONTEST,
  COUNT
};

/**
 * @param page the tab to open; std::nullopt opens the one shown last
 */
void dlgStatusShowModal(std::optional<StatusPage> page);

void dlgCreditsShowModal(UI::SingleWindow &parent);

void
dlgQuickMenuShowModal(UI::SingleWindow &parent) noexcept;
