// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "XShapePoint.hpp"

#include <vector>

/**
 * Douglas–Peucker keep-flags for src[0..n).  First and last are kept.
 * #eps2 is the squared perpendicular tolerance in #ShapePoint units.
 */
void
SimplifyRingRDP(const ShapePoint *src, unsigned n, ShapeScalar eps2,
                std::vector<char> &keep) noexcept;

/**
 * Append one open polyline simplified to #eps.
 * A part that collapses to a single segment shorter than #eps
 * (a two-point ramp, a straight run) is omitted.
 */
void
AppendSimplifiedLine(const ShapePoint *src, unsigned n, ShapeScalar eps,
                     std::vector<ShapePoint> &points,
                     std::vector<unsigned> &counts) noexcept;
