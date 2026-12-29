// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "Renderer/TextRowListItemRenderer.hpp"
#include "ui/canvas/Icon.hpp"

#include <functional>

namespace WeatherMapOverlay {

/** Shared EUMET weather-list and layer-picker row rendering. */
class EumetLayerRenderer final : public TextRowListItemRenderer {
public:
  struct Item {
    const char *label;
    int layer;
    bool active;
  };

  using ItemSource = std::function<Item(unsigned)>;

private:
  ItemSource item_source;
  MaskedIcon radar_icon;
  MaskedIcon satellite_icon;

public:
  explicit EumetLayerRenderer(ItemSource _item_source) noexcept;

  void Prepare() noexcept;

  void OnPaintItem(Canvas &canvas, const PixelRect rc,
                   unsigned i) noexcept override;
};

} // namespace WeatherMapOverlay
