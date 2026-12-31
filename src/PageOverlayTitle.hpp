// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "PageSettings.hpp"

#include <span>

class RaspStore;
struct BrokenDateTime;

/**
 * The overlay's own label, without the separator used when it is
 * joined onto a page title. False when the page has no overlay.
 * When @p frame_time is supplied, EUMET labels include that displayed
 * frame's UTC time.
 */
bool
FormatOverlayLabel(std::span<char> buffer,
                   const PageLayout &layout,
                   const RaspStore *rasp,
                   const BrokenDateTime *frame_time=nullptr) noexcept;
