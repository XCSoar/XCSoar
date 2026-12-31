// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "EumetLayerRenderer.hpp"

#include "Language/Language.hpp"
#include "Look/DialogLook.hpp"
#include "Renderer/BadgeRenderer.hpp"
#include "Resources.hpp"
#include "Screen/Layout.hpp"
#include "UIGlobals.hpp"
#include "Weather/EUMET/Provider.hpp"
#include "Weather/EUMETView/Satellite.hpp"
#include "Weather/EUMETView/SatellitePageOverlay.hpp"
#include "ui/canvas/Canvas.hpp"
#include "ui/dim/Rect.hpp"

#include <algorithm>
#include <cassert>
#include <utility>

namespace WeatherMapOverlay {

namespace {

int
DrawStatusBadge(Canvas &canvas, const PixelRect &rc,
                const char *text, BadgeStyle style) noexcept
{
  const auto &look = UIGlobals::GetDialogLook();
  const auto &font = *look.list.font;
  const PixelSize size = GetBadgeSize(font, text);
  const int padding = Layout::GetTextPadding();
  if (rc.right - padding <= rc.left + padding)
    return rc.right;

  PixelRect badge_rc;
  badge_rc.right = rc.right - padding;
  badge_rc.left = std::max(rc.left + padding,
                           badge_rc.right - int(size.width));
  badge_rc.top = rc.top +
    (int(rc.GetHeight()) - int(size.height)) / 2;
  badge_rc.bottom = badge_rc.top + int(size.height);

  DrawBadge(canvas, look, font, badge_rc, text, style, 0,
            style != BadgeStyle::NEUTRAL);
  return badge_rc.left - padding;
}

} // anonymous namespace

EumetLayerRenderer::EumetLayerRenderer(ItemSource _item_source) noexcept
  :item_source(std::move(_item_source))
{
  assert(static_cast<bool>(item_source));
}

void
EumetLayerRenderer::Prepare() noexcept
{
  radar_icon.LoadResource(IDB_WEATHER_RADAR_ALL);
  satellite_icon.LoadResource(IDB_WEATHER_SATELLITE_ALL);
}

void
EumetLayerRenderer::OnPaintItem(Canvas &canvas, const PixelRect rc,
                                unsigned i) noexcept
{
  const Item item = item_source(i);
  PixelRect name_rc = rc;
  if (item.active) {
    const char *label = item.layer >= 0
      ? C_("Status", "Current page") : _("Active");
    name_rc.right = DrawStatusBadge(canvas, rc, label,
                                    BadgeStyle::ACCENT);
  }

  if (EUMET::IsSatelliteLayer(item.layer) &&
      EUMETView::IsLayerEmpty(EUMET::GetSatelliteLayer(item.layer)))
    /* the server answered but the product had nothing to draw here:
       say so, rather than leaving an empty map to be read as a slow
       download */
    name_rc.right = DrawStatusBadge(canvas, name_rc, _("no data"),
                                    BadgeStyle::NEUTRAL);

  const unsigned padding = Layout::GetTextPadding();
  const unsigned icon_size = rc.GetHeight() > 2 * padding
    ? rc.GetHeight() - 2 * padding : 0;
  if (icon_size > 0 && radar_icon.IsDefined() &&
      satellite_icon.IsDefined()) {
    const MaskedIcon *icon = nullptr;
    if (EUMET::IsRadarLayer(item.layer))
      icon = &radar_icon;
    else if (EUMET::IsSatelliteLayer(item.layer))
      icon = &satellite_icon;
    if (icon != nullptr) {
      const PixelPoint center{
        rc.left + int(padding + icon_size / 2),
        rc.top + int(rc.GetHeight() / 2),
      };
      icon->Draw(canvas, center, icon_size);
    }

    /* Keep the text column aligned when a direct image has no icon. */
    name_rc.left += int(icon_size + 2 * padding);
  }

  row_renderer.DrawTextRow(canvas, name_rc, item.label);
}

} // namespace WeatherMapOverlay
