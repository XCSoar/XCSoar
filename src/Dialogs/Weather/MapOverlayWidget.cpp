// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "MapOverlayWidget.hpp"
#include "Dialogs/CoFunctionDialog.hpp"
#include "Dialogs/Error.hpp"
#include "UIGlobals.hpp"
#include "ui/canvas/Bitmap.hpp"
#include "ui/canvas/Canvas.hpp"
#include "Form/Button.hpp"
#include "Form/ButtonPanel.hpp"
#include "Widget/ButtonPanelWidget.hpp"
#include "Widget/TwoWidgets.hpp"
#include "Widget/TextListWidget.hpp"
#include "Widget/ViewImageWidget.hpp"
#include "MapWindow/OverlayBitmap.hpp"
#include "MapWindow/GlueMapWindow.hpp"
#include "Language/Language.hpp"
#include "Weather/PCMet/Overlays.hpp"
#include "WeatherOverlayDraft.hpp"
#include "Weather/OPERA/Radar.hpp"
#include "Weather/OPERA/RadarPageOverlay.hpp"
#include "Weather/EUMETView/Satellite.hpp"
#include "Weather/EUMETView/SatellitePageOverlay.hpp"
#include "Interface.hpp"
#include "LocalPath.hpp"
#include "LogFile.hpp"
#include "Operation/PluggableOperationEnvironment.hpp"
#include "co/Task.hxx"
#include "net/http/Init.hpp"
#include "system/Path.hpp"
#include "system/FileUtil.hpp"
#include "util/StaticString.hxx"
#include "util/StringAPI.hxx"
#include "util/StringCompare.hxx"

#include <algorithm>
#include <optional>
#include <vector>

class WeatherMapOverlayListWidget final
  : public TextListWidget {

  struct Item {
    StaticString<96> name;
    AllocatedPath path;

    std::unique_ptr<PCMet::OverlayInfo> pc_met;

    /** Index into OPERA::GetProducts(), or -1 for other entries. */
    int radar_product = -1;

    /** Index into EUMETView::GetLayers(), or -1 for other entries. */
    int satellite_layer = -1;

    explicit Item(PCMet::OverlayInfo &&_pc_met)
      :name(_pc_met.label.c_str()), path(_pc_met.path.c_str()),
       pc_met(new PCMet::OverlayInfo(std::move(_pc_met))) {}

    struct Radar { int product; };

    explicit Item(Radar r)
      :radar_product(r.product) {
      name.Format("%s: %s", _("Radar"),
                  gettext(OPERA::GetProduct(unsigned(r.product)).label));
    }

    struct Satellite { int layer; };

    explicit Item(Satellite s)
      :satellite_layer(s.layer) {
      name.Format("%s: %s", _("Satellite"),
                  gettext(EUMETView::GetLayer(s.layer).label));
    }

    Item(const char *_name, Path _path)
      :name(_name), path(_path) {}

    bool operator<(const Item &other) const {
      return StringCollate(name, other.name) < 0;
    }
  };

  ViewImageWidget *preview_widget;
  Bitmap preview_bitmap;

  ButtonPanelWidget *buttons_widget;

  Button *action_button, *update_button;
  Button *pages_setup_button;

  std::vector<Item> items;

  int active_index = -1;

  WeatherOverlayDraft::State overlay;
  bool draft_active = false;

public:
  void SetPreview(ViewImageWidget &_preview_widget) {
    preview_widget = &_preview_widget;
  }

  void SetButtonPanel(ButtonPanelWidget &_buttons) {
    buttons_widget = &_buttons;
  }

  void CreateButtons(ButtonPanel &buttons);

private:
  static bool IsEumetItem(const Item &item) noexcept {
    return item.radar_product >= 0 || item.satellite_layer >= 0;
  }

  static PageLayout::Overlay GetItemOverlay(const Item &item) noexcept {
    if (item.radar_product >= 0)
      return PageLayout::Overlay::RADAR;
    if (item.satellite_layer >= 0)
      return PageLayout::Overlay::SATELLITE;
    return PageLayout::Overlay::NONE;
  }

  int FindItemByName(const char *name) const {
    unsigned i = 0;
    for (const auto &item : items) {
      if (item.name == name)
        return i;
      ++i;
    }

    return -1;
  }

  int FindActiveIndex() const {
    const auto &settings = CommonInterface::GetUISettings().pages;
    const unsigned current =
      CommonInterface::GetUIState().pages.current_index;

    if (current < settings.n_pages) {
      const auto &page = settings.pages[current];
      if (page.IsDefined() && page.IsMapMain()) {
        unsigned i = 0;
        for (const auto &item : items) {
          if (page.overlay == PageLayout::Overlay::RADAR &&
              item.radar_product == page.radar_product)
            return int(i);
          if (page.overlay == PageLayout::Overlay::SATELLITE &&
              item.satellite_layer == page.satellite_layer)
            return int(i);
          ++i;
        }

        if (page.overlay == PageLayout::Overlay::RADAR ||
            page.overlay == PageLayout::Overlay::SATELLITE)
          /* do not mark a direct bitmap while an EUMET page is
             configured; its product/layer owns the active row */
          return -1;
      }
    }

    /* PCMet and local images have no per-page representation, so
       retain their existing bitmap-label fallback */
    const auto *map = UIGlobals::GetMap();
    if (map == nullptr)
      return -1;

    const MapOverlay *o = map->GetOverlay();
    if (o == nullptr)
      return -1;

    const auto *ob = dynamic_cast<const MapOverlayBitmap *>(o);
    if (ob == nullptr)
      return -1;

    const int index = FindItemByName(ob->GetLabel());
    return index >= 0 && !IsEumetItem(items[index]) ? index : -1;
  }

  void LoadDraftForCurrentPage() noexcept {
    auto provider = PageLayout::Overlay::RADAR;
    const auto &settings = CommonInterface::GetUISettings().pages;
    const unsigned current =
      CommonInterface::GetUIState().pages.current_index;

    if (current < settings.n_pages) {
      const auto &page = settings.pages[current];
      if (page.IsDefined() && page.IsMapMain() &&
          (page.overlay == PageLayout::Overlay::RADAR ||
           page.overlay == PageLayout::Overlay::SATELLITE))
        provider = page.overlay;
    }

    overlay.Load(provider);
    draft_active = true;
  }

  void SelectDraftItem() noexcept {
    if (!draft_active)
      return;

    unsigned i = 0;
    for (const auto &item : items) {
      if ((overlay.draft.overlay == PageLayout::Overlay::RADAR &&
           item.radar_product == overlay.draft.radar_product) ||
          (overlay.draft.overlay == PageLayout::Overlay::SATELLITE &&
           item.satellite_layer == overlay.draft.satellite_layer)) {
        GetList().SetCursorIndex(i);
        return;
      }
      ++i;
    }
  }

  void SelectItemDraft(unsigned i) {
    if (i >= items.size() || !IsEumetItem(items[i]))
      return;

    const auto &item = items[i];
    const auto provider = GetItemOverlay(item);
    if (!draft_active || overlay.draft.overlay != provider) {
      overlay.Load(provider);
      draft_active = true;
    }

    if (provider == PageLayout::Overlay::RADAR)
      overlay.draft.radar_product = item.radar_product;
    else
      overlay.draft.satellite_layer = item.satellite_layer;

    overlay.draft.Normalise();
  }

  void UpdateButtons(unsigned i) {
    pages_setup_button->SetEnabled(true);

    if (i >= items.size()) {
      action_button->SetEnabled(false);
      update_button->SetEnabled(false);
      return;
    }

    const auto &item = items[i];

    if (!IsEumetItem(item)) {
      action_button->SetCaption(int(i) == active_index
                                ? _("Disable") : _("Use"));
      action_button->SetEnabled(true);

      update_button->SetCaption(_("Update"));
      const auto &settings =
        CommonInterface::GetComputerSettings().weather.pcmet;
      update_button->SetEnabled(item.pc_met != nullptr &&
                                settings.ftp_credentials.IsDefined());
      return;
    }

    action_button->SetCaption(C_("Button", "Apply to page"));
    update_button->SetCaption(C_("Button", "Add page"));

    if (!draft_active) {
      action_button->SetEnabled(false);
      update_button->SetEnabled(false);
      return;
    }

    overlay.SyncButtons(action_button, update_button);
  }

  void UpdateActiveIndex() {
    active_index = FindActiveIndex();
    UpdateButtons(GetList().GetCursorIndex());
    GetList().Invalidate();
  }

  void UpdateList();

  void UpdatePreview(Path path) {
    preview_widget->SetBitmap(nullptr);

    preview_bitmap.Reset();
    try {
      if (path == nullptr || !preview_bitmap.LoadFile(path))
        return;
    } catch (const std::exception &e) {
      return;
    }

    preview_widget->SetBitmap(preview_bitmap);
  }

  void UpdatePreview() {
    const unsigned i = GetList().GetCursorIndex();
    if (i >= items.size()) {
      preview_widget->SetBitmap(nullptr);
      return;
    }

    UpdatePreview(items[i].path);
  }

protected:
  /* virtual methods from Widget */
  void Prepare(ContainerWindow &parent,
               const PixelRect &rc) noexcept override {
    CreateButtons(buttons_widget->GetButtonPanel());
    TextListWidget::Prepare(parent, rc);
    UpdateList();
    LoadDraftForCurrentPage();
    SelectDraftItem();
    UpdateButtons(GetList().GetCursorIndex());
  }

  void Show(const PixelRect &rc) noexcept override {
    TextListWidget::Show(rc);
    UpdatePreview();
    UpdateButtons(GetList().GetCursorIndex());
  }

  /* virtual methods from TextListWidget */
  const char *GetRowText(unsigned i) const noexcept override {
    return items[i].name.c_str();
  }

  /* virtual methods from ListItemRenderer */
  void OnPaintItem(Canvas &canvas, PixelRect rc,
                   unsigned i) noexcept override {
    if (int(i) == active_index) {
      rc.left = row_renderer.DrawColumn(canvas, rc, " > ");
      rc.right = row_renderer.DrawRightColumn(canvas, rc, " < ");
    }

    if (const int layer = items[i].satellite_layer;
        layer >= 0 && EUMETView::IsLayerEmpty(layer))
      /* the server answered but the product had nothing to draw here:
         say so, rather than leaving an empty map to be read as a slow
         download */
      rc.right = row_renderer.DrawRightColumn(canvas, rc, _("no data"));

    TextListWidget::OnPaintItem(canvas, rc, i);
  }

  /* virtual methods from ListCursorHandler */
  void OnCursorMoved(unsigned i) noexcept override {
    if (i >= items.size())
      return;

    SelectItemDraft(i);
    UpdatePreview(items[i].path);
    UpdateButtons(i);
  }

  bool CanActivateItem([[maybe_unused]] unsigned i) const noexcept override {
    return true;
  }

  void OnActivateItem(unsigned i) noexcept override {
    PrimaryClicked(i);
  }

private:
  void SetOverlay(Path path, const char *label=nullptr);

  void UseClicked(unsigned i);
  void UpdateClicked();

  void PrimaryClicked(unsigned i) {
    if (i >= items.size())
      return;

    if (IsEumetItem(items[i])) {
      if (draft_active && overlay.ApplyIfDirty()) {
        UpdateActiveIndex();
        UpdatePreview();
      }
    } else {
      UseClicked(i);
    }
  }

  void SecondaryClicked() {
    const unsigned i = GetList().GetCursorIndex();
    if (i >= items.size())
      return;

    if (IsEumetItem(items[i])) {
      if (draft_active) {
        overlay.AddPage(action_button, update_button);
        UpdateButtons(i);
      }
    } else {
      UpdateClicked();
    }
  }

  void PagesSetupClicked() {
    WeatherOverlayDraft::OpenPagesConfig();
    LoadDraftForCurrentPage();
    SelectDraftItem();
    UpdateActiveIndex();
    UpdatePreview();
  }

  void DisableClicked() {
    auto *map = UIGlobals::GetMap();
    if (map != nullptr)
      map->SetOverlay(nullptr);

    UpdateActiveIndex();
  }
};

void
WeatherMapOverlayListWidget::CreateButtons(ButtonPanel &buttons)
{
  action_button = buttons.Add(_("Use"), [this](){
    PrimaryClicked(GetList().GetCursorIndex());
  });
  update_button = buttons.Add(_("Update"), [this](){
    SecondaryClicked();
  });
  pages_setup_button = buttons.Add(C_("Button", "Pages setup"), [this](){
    PagesSetupClicked();
  });
}

void
WeatherMapOverlayListWidget::UpdateList()
{
  items.clear();

  const auto &pc_met_settings =
    CommonInterface::GetComputerSettings().weather.pcmet;
  if (pc_met_settings.ftp_credentials.IsDefined())
    for (auto &i : PCMet::CollectOverlays())
      items.emplace_back(std::move(i));

  /* OPERA radar products and EUMETView satellite layers share the
     same per-page draft model as the other weather providers */
  for (unsigned i = 0; i < OPERA::GetProducts().size(); ++i)
    items.emplace_back(Item::Radar{int(i)});

  for (std::size_t i = 0; i < EUMETView::GetLayers().size(); ++i)
    items.emplace_back(Item::Satellite{int(i)});

  struct Visitor : public File::Visitor {
    std::vector<Item> &items;

    explicit Visitor(std::vector<Item> &_items):items(_items) {}

    void Visit(Path path, Path filename) override {
      items.emplace_back(filename.c_str(), path);
    }
  } visitor(items);

  const auto weather_path = LocalPath("weather");
  const auto overlay_path = AllocatedPath::Build(weather_path, "overlay");
  Directory::VisitSpecificFiles(overlay_path, "*.tif", visitor);
  Directory::VisitSpecificFiles(overlay_path, "*.tiff", visitor);

  const unsigned n = items.size();

  if (n > 0)
    std::sort(items.begin(), items.end());

  ListControl &list_control = GetList();
  list_control.SetLength(n);
  list_control.Invalidate();

  UpdateActiveIndex();
}

/**
 * Set up reasonable defaults for the given overlay.
 */
static void
SetupOverlay(MapOverlayBitmap &bmp, Path::const_pointer name)
{
  /* File name convention according to DWD paper:
   *
   * nb_mod_met_chart_lv_level_p_step_run
   *
   * nb = product (NinJo batch)
   * mod = model ("icon", "coseu", "cosde")
   * met = contents ("hwx", "ome", "nptw", "eis", ...)
   * chart = area
   * lb = level code
   * level = level (m or hPa)
   * p = code for predicted time
   * step = predicted time
   * run = model run [HHmm]
   */

  /* configure a default, just in case this overlay type is unknown */
  bmp.SetAlpha(0.5);

  if (StringStartsWithIgnoreCase(name, "nb_")) {
    name += 3;

    /* skip "model", go to "met" */
    auto underscore = StringFind(name, '_');
    if (underscore != nullptr) {
      name = underscore + 1;

      if (StringStartsWithIgnoreCase(name, "ome_")) {
        /* vertical wind */
        bmp.SetAlpha(0.5);
      } else if (StringStartsWithIgnoreCase(name, "w_")) {
        /* horizontal wind */
        bmp.SetAlpha(0.7);
      }
    }
  } else if (StringStartsWithIgnoreCase(name, "sat_")) {
    bmp.IgnoreBitmapAlpha();
    bmp.SetAlpha(0.9);
  } else if (StringStartsWithIgnoreCase(name, "pg_")) {
    /* precipitation */
    bmp.SetAlpha(0.4);
  } else if (StringStartsWithIgnoreCase(name, "Vertikalwind")) {
    /* name of a draft file I got from DWD */
    // TODO: remove obsolete prefix
    bmp.IgnoreBitmapAlpha();
    bmp.SetAlpha(0.4);
  }
}

void
WeatherMapOverlayListWidget::SetOverlay(Path path, const char *label)
{
  auto *map = UIGlobals::GetMap();
  if (map == nullptr)
    return;

  std::unique_ptr<MapOverlayBitmap> bmp;
  try {
    bmp.reset(new MapOverlayBitmap(path));
  } catch (...) {
    ShowError(std::current_exception(), _("Weather"));
    return;
  }

  SetupOverlay(*bmp, path.GetBase().c_str());

  if (label != nullptr)
    bmp->SetLabel(label);

  map->SetOverlay(std::move(bmp));

  UpdateActiveIndex();
}

void
WeatherMapOverlayListWidget::UseClicked(unsigned i)
{
  if (i >= items.size() || IsEumetItem(items[i]))
    return;

  if (int(i) == active_index) {
    DisableClicked();
    return;
  }

  const char *label = nullptr;
  auto &item = items[i];

  if (item.pc_met) {
    const auto &info = *item.pc_met;
    label = info.label.c_str();
    if (item.path == nullptr) {
      const auto &settings =
        CommonInterface::GetComputerSettings().weather.pcmet;

      try {
        PluggableOperationEnvironment env;

        auto overlay = ShowCoFunctionDialog(
          UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
          _("Download"),
          PCMet::DownloadOverlay(info, BrokenDateTime::NowUTC(),
                                 settings, *Net::curl, env),
          &env);
        if (!overlay)
          return;

        item.path = std::move(overlay->path);
        UpdatePreview(item.path);
      } catch (...) {
        LogError(std::current_exception(), "pc_met download");
        ShowError(std::current_exception(), "Flugwetter");
        return;
      }
    }
  }

  if (item.path == nullptr)
    return;

  /* a direct bitmap occupies the first slot; do not leave a tile
     block holding the other slots underneath it */
  if (EUMETView::GetActiveLayer() >= 0)
    EUMETView::DeactivatePageOverlay();
  OPERA::DeactivatePageOverlay();

  SetOverlay(item.path, label);
  UpdateButtons(i);
}

void
WeatherMapOverlayListWidget::UpdateClicked()
{
  const auto &settings =
    CommonInterface::GetComputerSettings().weather.pcmet;
  if (!settings.ftp_credentials.IsDefined())
    return;

  const BrokenDateTime now = BrokenDateTime::NowUTC();
  int i = 0;
  for (auto &item : items) {
    if (item.pc_met) {
      try {
        const auto &info = *item.pc_met;

        PluggableOperationEnvironment env;

        auto overlay = ShowCoFunctionDialog(
          UIGlobals::GetMainWindow(), UIGlobals::GetDialogLook(),
          _("Download"),
          PCMet::DownloadOverlay(info, now, settings, *Net::curl, env),
          &env);
        if (!overlay)
          return;

        if (i == active_index) {
          if (EUMETView::GetActiveLayer() >= 0)
            EUMETView::DeactivatePageOverlay();
          OPERA::DeactivatePageOverlay();
          SetOverlay(overlay->path, info.label.c_str());
        }
        item.path = std::move(overlay->path);
      } catch (...) {
        LogError(std::current_exception(), "pc_met download");
        ShowError(std::current_exception(), "Flugwetter");
        break;
      }
    }
    ++i;
  }
  UpdatePreview();
  UpdateButtons(GetList().GetCursorIndex());
}

std::unique_ptr<Widget>
CreateWeatherMapOverlayWidget()
{
  auto two = std::make_unique<TwoWidgets>(
    std::make_unique<WeatherMapOverlayListWidget>(),
    std::make_unique<ViewImageWidget>(), false);
  auto &list = (WeatherMapOverlayListWidget &)two->GetFirst();
  auto &view = (ViewImageWidget &)two->GetSecond();

  auto buttons =
    std::make_unique<ButtonPanelWidget>(std::move(two),
                                        ButtonPanelWidget::Alignment::BOTTOM);
  list.SetPreview(view);
  list.SetButtonPanel(*buttons);
  return buttons;
}
