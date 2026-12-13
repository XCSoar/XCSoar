// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "StartupDialog.hpp"
#include "Error.hpp"
#include "Form/Button.hpp"
#include "Form/DataField/File.hpp"
#include "Form/DataField/Listener.hpp"
#include "Form/Form.hpp"
#include "Gauge/LogoView.hpp"
#include "Language/Language.hpp"
#include "DataFilePath.hpp"
#include "LocalPath.hpp"
#include "LogFile.hpp"
#include "Look/DialogLook.hpp"
#include "Profile/Keys.hpp"
#include "Profile/Map.hpp"
#include "Profile/Profile.hpp"
#include "Repository/FileType.hpp"
#include "ProfileListDialog.hpp"
#include "ComboPicker.hpp"
#include "ProfilePasswordDialog.hpp"
#include "Screen/Layout.hpp"
#include "Session/SessionState.hpp"
#include "UIGlobals.hpp"
#include "Widget/RowFormWidget.hpp"
#include "Widget/TwoWidgets.hpp"
#include "WidgetDialog.hpp"
#include "system/FileUtil.hpp"
#include "ui/canvas/Canvas.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>

class LogoWindow final : public PaintWindow {
  LogoView logo;
  bool dark_mode;

public:
  explicit LogoWindow(bool _dark_mode = false,
                     Color _background_color = COLOR_WHITE) noexcept
    :dark_mode(_dark_mode), background_color(_background_color) {}

protected:
  void OnPaint(Canvas &canvas) noexcept override {
    canvas.Clear(background_color);
    logo.draw(canvas, GetClientRect(), dark_mode);
  }

private:
  Color background_color;
};

class LogoQuitWidget final : public NullWidget {
  const ButtonLook &look;
  WndForm &dialog;

  LogoWindow logo;
  Button quit;

public:
  LogoQuitWidget(const ButtonLook &_look, WndForm &_dialog,
                 bool dark_mode, Color background_color) noexcept
    :look(_look), dialog(_dialog), logo(dark_mode, background_color) {}

private:
  PixelRect GetButtonRect(PixelRect rc) noexcept {
    rc.left = rc.right - Layout::Scale(75);
    rc.bottom = rc.top + Layout::GetMaximumControlHeight();
    return rc;
  }

public:
  /* virtual methods from class Widget */
  PixelSize GetMinimumSize() const noexcept override {
    /* the logo may shrink to the "Quit" button: the rows below
       must keep "Continue" on the screen */
    return { 150u, Layout::GetMaximumControlHeight() };
  }

  PixelSize GetMaximumSize() const noexcept override {
    /* use as much as possible */
    return { 8192, 8192 };
  }

  void Prepare(ContainerWindow &parent,
               const PixelRect &rc) noexcept override {
    WindowStyle style;
    style.Hide();

    WindowStyle button_style(style);
    button_style.Hide();
    button_style.TabStop();

    quit.Create(parent, look, _("Quit"), rc,
                button_style, dialog.MakeModalResultCallback(mrCancel));
    logo.Create(parent, rc, style);
  }

  void Show(const PixelRect &rc) noexcept override {
    quit.MoveAndShow(GetButtonRect(rc));
    logo.MoveAndShow(rc);
  }

  void Hide() noexcept override {
    quit.FastHide();
    logo.FastHide();
  }

  void Move(const PixelRect &rc) noexcept override {
    quit.Move(GetButtonRect(rc));
    logo.Move(rc);
  }
};

static constexpr std::size_t N_COMPANIONS =
  std::size(Profile::companion_types);

/** The row of the device file, which the plane goes with. */
static constexpr std::size_t DEVICE_COMPANION =
  std::find(std::begin(Profile::companion_types),
            std::end(Profile::companion_types), FileType::DEVICE) -
  std::begin(Profile::companion_types);

/** One field per entry of Profile::companion_types. */
using CompanionFields = std::array<FileDataField *, N_COMPANIONS>;

class StartupWidget final : public RowFormWidget, DataFieldListener {
  enum Controls {
    PROFILE,
    FIRST_COMPANION,
    PLANE = FIRST_COMPANION + N_COMPANIONS,
    CONTINUE,
  };

  TWidgetDialog<TwoWidgets> &dialog;
  FileDataField *const profile_df;
  const CompanionFields companion_dfs;
  FileDataField *const plane_df;

  /** the profile whose companion files were last preselected */
  AllocatedPath followed_profile = nullptr;

  /** what each companion row was preselected to */
  std::array<AllocatedPath, N_COMPANIONS> preselected;

  /**
   * Has the row offered a choice?  What it shows then stays chosen
   * even if files deleted in the picker leave only that one.
   */
  std::array<bool, N_COMPANIONS> offered{};
  bool plane_offered = false;

  /**
   * What this dialog has selected in the plane row; a plane the pilot
   * picks differs from it, and stays.
   */
  AllocatedPath preselected_plane;

public:
  StartupWidget(const DialogLook &look,
                TWidgetDialog<TwoWidgets> &_dialog,
                FileDataField *_profile_df,
                const CompanionFields &_companion_dfs,
                FileDataField *_plane_df) noexcept
    :RowFormWidget(look), dialog(_dialog),
     profile_df(_profile_df), companion_dfs(_companion_dfs),
     plane_df(_plane_df) {}

  /* virtual methods from class Widget */
  void Prepare(ContainerWindow &parent,
               const PixelRect &rc) noexcept override;
  bool Save(bool &changed) noexcept override;

  bool SetFocus() noexcept override {
    /* focus the "Continue" button by default */
    GetRow(CONTINUE).SetFocus();
    return true;
  }

private:
  void UpdateRowVisibility() noexcept;
  void RememberCompanionPreselection() noexcept;
  void FollowProfile(Path profile) noexcept;
  void FollowDevice() noexcept;

  /* virtual methods from class DataFieldListener */
  void OnModified(DataField &df) noexcept override;
};

[[gnu::pure]]
static bool
HasChoice(const FileDataField &df) noexcept
{
  /* not counting the empty entry of the plane row */
  unsigned n = 0;
  for (unsigned i = 0, size = df.size(); i < size; ++i)
    if (!df.GetItem(i).path.empty())
      ++n;

  return n > 1;
}

/**
 * Was this file named with an option such as -pilot=?  Its row has
 * no list then, and stays hidden.
 */
[[gnu::pure]]
static bool
IsGivenOnCommandLine(const FileDataField &df) noexcept
{
  const auto type = df.GetFileType();
  /* before this dialog has chosen one, only -profile= sets the
     profile */
  return (type == FileType::PROFILE
          ? Profile::GetPath()
          : Profile::GetChosenStoreFile(type)) != nullptr;
}

/**
 * The file the user has picked, or nullptr to let Profile::Load()
 * find the one that goes with the profile when there was nothing to
 * choose from.
 *
 * @param preselected what the row showed before the user touched it;
 * a different value is a choice even if the picker has left only one
 * file in the list
 * @param offered the row has offered a choice
 */
[[gnu::pure]]
static Path
GetChosenFile(const FileDataField &df, Path preselected,
              bool offered) noexcept
{
  const Path value = df.GetValue();
  if (value == nullptr || value.empty())
    return nullptr;

  return offered || HasChoice(df) || value != preselected
    ? value
    : nullptr;
}

/**
 * Like GetChosenFile(), but picking the empty entry instead of a
 * plane is a choice, too: the vario supplies the polar.
 */
[[gnu::pure]]
static Path
GetChosenPlane(const FileDataField &df, Path preselected,
               bool offered) noexcept
{
  const Path value = df.GetValue();
  if ((value == nullptr || value.empty()) &&
      preselected != nullptr && !preselected.empty())
    return Path("");

  return GetChosenFile(df, preselected, offered);
}

/**
 * Select the companion file that goes with this profile:
 * the one named like it, also if Profile::Load() is yet to create it
 * from a profile that still holds its settings.  One beside a profile
 * from outside the "profiles" folder is not in the list.
 */
static bool
SelectFileLike(FileDataField &df, Path profile) noexcept
{
  const auto type = df.GetFileType();
  const auto path = Profile::GetStorePathLike(profile, type);
  if (df.Find(path) < 0 && !File::Exists(path) &&
      !Profile::NeedsStoreFile(profile, type))
    return false;

  df.ForceModify(path);
  return true;
}

/**
 * Select the plane that a profile from before the Plane row still
 * names, or the empty entry if it has none.
 */
static bool
SelectLegacyPlane(FileDataField &df, Path profile) noexcept
{
  if (!HasChoice(df))
    return false;

  const auto path = Profile::GetLegacyPlanePath(profile);
  if (!path)
    return false;

  if (*path == nullptr) {
    /* the vario supplies the polar: the profile loads no plane */
    df.ForceModify(Path(""));
    return true;
  }

  /* ForceModify() adds a plane that this dialog does not list: one
     from elsewhere, or one that is gone, which the profile names as
     before so that its own polar is used */
  df.ForceModify(*path);
  return true;
}

static bool
SelectFileCallback([[maybe_unused]] const char *caption, DataField &_df,
                   [[maybe_unused]] const char *help_text) noexcept
{
  FileDataField &df = (FileDataField &)_df;

  const AllocatedPath previous(df.GetValue());
  const bool previous_existed = File::Exists(previous);
  const auto path = SelectProfileDialog(previous, df.GetFileType());

  /* keep the choice unless it was deleted: it may be a file yet to
     be created, or one from a place this dialog does not scan */
  const bool keep = !previous.empty() &&
    (!previous_existed || File::Exists(previous));

  /* files may have been created or deleted in the picker; the rows
     that follow this one hear only of the file it ends up with */
  df.Rescan(GetFileTypePatterns(df.GetFileType()),
            path != nullptr ? Path(path) : keep ? Path(previous) : nullptr);

  return df.GetValue() != previous;
}

static const char *
GetCompanionCaption(FileType type) noexcept
{
  switch (type) {
  case FileType::PILOT:
    return _("Pilot");

  case FileType::REGION:
    return _("Region");

  default:
    return _("Device");
  }
}

/**
 * The plain list: planes are neither downloaded nor managed here.
 */
static bool
SelectPlaneCallback(const char *caption, DataField &df,
                    const char *help_text) noexcept
{
  return ComboPicker(caption, df, help_text);
}

void
StartupWidget::Prepare([[maybe_unused]] ContainerWindow &parent,
                       [[maybe_unused]] const PixelRect &rc) noexcept
{
  profile_df->SetListener(this);
  for (auto *df : companion_dfs)
    df->SetListener(this);

  followed_profile = profile_df->GetValue();
  RememberCompanionPreselection();
  preselected_plane = plane_df->GetValue();

  Add(_("Profile"), nullptr, profile_df)
    ->SetEditCallback(SelectFileCallback);
  for (auto *df : companion_dfs)
    Add(GetCompanionCaption(df->GetFileType()), nullptr, df)
      ->SetEditCallback(SelectFileCallback);
  Add(_("Plane"), nullptr, plane_df)
    ->SetEditCallback(SelectPlaneCallback);

  AddButton(_("Continue"), dialog.MakeModalResultCallback(mrOK));

  UpdateRowVisibility();
}

void
StartupWidget::RememberCompanionPreselection() noexcept
{
  for (std::size_t i = 0; i < N_COMPANIONS; ++i)
    preselected[i] = companion_dfs[i]->GetValue();
}

/**
 * Is this a profile outside the data directory, which brings its own
 * (see SelectProfile())?  One given with -profile= is loaded where it
 * is, as before.
 */
[[gnu::pure]]
static bool
BringsDataPath(const FileDataField &profile_df) noexcept
{
  const Path profile = profile_df.GetValue();
  return !IsGivenOnCommandLine(profile_df) &&
    profile != nullptr && !profile.empty() &&
    RelativePath(profile) == nullptr;
}

void
StartupWidget::UpdateRowVisibility() noexcept
{
  /* the other rows list the files of the data directory that such a
     profile leaves; its own are chosen after the switch */
  const bool same_data_path = !BringsDataPath(*profile_df);

  SetRowAvailable(PROFILE, HasChoice(*profile_df));
  for (std::size_t i = 0; i < N_COMPANIONS; ++i) {
    offered[i] = offered[i] || HasChoice(*companion_dfs[i]);
    SetRowAvailable(FIRST_COMPANION + i,
                    same_data_path && HasChoice(*companion_dfs[i]));
  }

  plane_offered = plane_offered || HasChoice(*plane_df);
  SetRowAvailable(PLANE, same_data_path && HasChoice(*plane_df));
}

void
StartupWidget::OnModified(DataField &df) noexcept
{
  UpdateRowVisibility();
  /* a row less or more changes how much room the logo gets */
  dialog.GetWidget().UpdateLayout();

  if (&df == companion_dfs[DEVICE_COMPANION]) {
    FollowDevice();
    return;
  }

  if (&df != profile_df)
    return;

  const Path profile = profile_df->GetValue();
  if (profile == followed_profile)
    /* only the list of profiles has changed */
    return;

  FollowProfile(profile);
}

static bool
SelectLastUsed(FileDataField &df, Path path) noexcept;

static void
SelectDevicePlane(FileDataField &df,
                  const FileDataField &device_df) noexcept;

void
StartupWidget::FollowProfile(Path profile) noexcept
{
  followed_profile = profile;
  for (std::size_t i = 0; i < N_COMPANIONS; ++i) {
    auto &df = *companion_dfs[i];
    if (IsGivenOnCommandLine(df))
      continue;

    const auto type = df.GetFileType();
    const Path value = df.GetValue();
    const bool for_previous_profile =
      value != nullptr && !value.empty() && !File::Exists(value);
    if (for_previous_profile)
      /* drop the files that were to be created for it */
      df.Rescan(GetFileTypePatterns(type));

    if (!SelectFileLike(df, profile) && for_previous_profile)
      SelectLastUsed(df, Profile::GetLastStorePath(type));

    GetControl(FIRST_COMPANION + i).RefreshDisplay();
  }

  if (!IsGivenOnCommandLine(*plane_df) &&
      SelectLegacyPlane(*plane_df, profile)) {
    preselected_plane = plane_df->GetValue();
    GetControl(PLANE).RefreshDisplay();
  } else
    FollowDevice();

  RememberCompanionPreselection();
}

void
StartupWidget::FollowDevice() noexcept
{
  /* a plane picked by hand stays */
  if (IsGivenOnCommandLine(*plane_df) ||
      plane_df->GetValue() != preselected_plane)
    return;

  SelectDevicePlane(*plane_df, *companion_dfs[DEVICE_COMPANION]);
  preselected_plane = plane_df->GetValue();
  GetControl(PLANE).RefreshDisplay();
}

static bool
SelectProfile(Path path) noexcept
{
  try {
    if (!CheckProfilePasswordResult(CheckProfileFilePassword(path)))
      return false;
  } catch (...) {
    ShowError(std::current_exception(), _("Password"));
    return false;
  }

  Profile::SetFiles(path);

  if (RelativePath(path) == nullptr) {
    /* A profile outside the current data root brings its own root.
       profiles/foo.prf belongs to the directory above profiles/. */
    if (const auto root = DataPathForProfile(path); root != nullptr)
      SetPrimaryDataPath(root);
  }

  return true;
}

bool
StartupWidget::Save(bool &changed) noexcept
{
  const Path profile = profile_df->GetValue();
  const bool brings_data_path = BringsDataPath(*profile_df);
  if (IsGivenOnCommandLine(*profile_df)) {
    /* loaded as before, without asking for its password */
  } else if (profile == nullptr || profile.empty()) {
    /* there is none, or the last one was deleted in the picker:
       start with the default profile */
    Profile::SetFiles(nullptr);
  } else if (!SelectProfile(profile))
    return false;

  for (std::size_t i = 0; i < N_COMPANIONS; ++i) {
    if (IsGivenOnCommandLine(*companion_dfs[i]))
      continue;

    /* a profile that brings its data directory: the rows, hidden,
       show the files of the directory we just left */
    Profile::SetStoreFile(companion_dfs[i]->GetFileType(),
                          brings_data_path
                          ? nullptr
                          : GetChosenFile(*companion_dfs[i],
                                          preselected[i], offered[i]));
  }

  if (!IsGivenOnCommandLine(*plane_df))
    Profile::SetStoreFile(FileType::PLANE,
                          brings_data_path
                          ? nullptr
                          : GetChosenPlane(*plane_df, preselected_plane,
                                           plane_offered));

  changed = true;

  return true;
}

/**
 * @param with_null start the list with an empty entry
 */
static std::unique_ptr<FileDataField>
ScanFiles(FileType type, bool with_null=false) noexcept
{
  auto df = std::make_unique<FileDataField>();
  df->SetFileType(type);
  df->SetHideSuffix(true);
  if (IsGivenOnCommandLine(*df))
    return df;

  if (with_null)
    df->AddNull();

  df->ScanDirectoryTop(GetFileTypePatterns(type));
  /* a row shows nothing until its list is loaded */
  df->EnsureLoaded();
  return df;
}

static bool
SelectLastUsed(FileDataField &df, Path path) noexcept
{
  if (path == nullptr || IsGivenOnCommandLine(df))
    return false;

  /* the lists that manage these files look in more places than this
     dialog does: SetValue() adds a file from there */
  if (df.Find(path) < 0 && !File::Exists(path))
    return false;

  df.SetValue(path);
  return df.GetValue() == path;
}

/**
 * Select the plane that goes with the device file, or the empty
 * entry if there is none.
 */
static void
SelectDevicePlane(FileDataField &df,
                  const FileDataField &device_df) noexcept
{
  if (IsGivenOnCommandLine(df))
    return;

  /* a device file given on the command line has no row */
  const Path device = IsGivenOnCommandLine(device_df)
    ? Profile::GetChosenStoreFile(FileType::DEVICE)
    : device_df.GetValue();
  const auto plane = Profile::FindDevicePlane(device);
  if (plane == nullptr || plane.empty() || !SelectLastUsed(df, plane))
    df.ForceModify(Path(""));
}

/**
 * A session file from before it knew the last profile: preselect the
 * most recently written one.
 */
static void
SelectNewestFile(FileDataField &df) noexcept
{
  unsigned best_index = 0;
  auto best_timestamp = std::chrono::system_clock::time_point::min();

  for (unsigned i = 0, n = df.size(); i < n; ++i) {
    const auto timestamp =
      File::GetLastModification(Path(df.GetItem(i).path));
    if (timestamp > best_timestamp) {
      best_timestamp = timestamp;
      best_index = i;
    }
  }

  df.SetIndex(best_index);
}

bool
dlgStartupShowModal() noexcept
{
  LogString("Startup dialog");

  auto profile_df = ScanFiles(FileType::PROFILE);
  const bool profile_given = IsGivenOnCommandLine(*profile_df);

  /* before counting the choices: a file used last may be in a place
     that was not scanned */
  const auto last_profile =
    Session::Settings().GetPath(ProfileKeys::LastProfile);
  if (profile_given)
    /* the other rows may still have a choice */
    profile_df->ForceModify(Profile::GetPath());
  else if (!SelectLastUsed(*profile_df, last_profile) &&
           profile_df->GetNumFiles() > 0)
    SelectNewestFile(*profile_df);

  const bool has_profile = profile_df->GetNumFiles() > 0;

  std::array<std::unique_ptr<FileDataField>, N_COMPANIONS> companion_dfs;
  for (std::size_t i = 0; i < N_COMPANIONS; ++i)
    companion_dfs[i] = ScanFiles(Profile::companion_types[i]);
  auto plane_df = ScanFiles(FileType::PLANE, true);

  const AllocatedPath profile(profile_df->GetValue());
  /* the files used last went with the profile used last */
  const bool same_profile = last_profile != nullptr &&
    profile == Path(last_profile);
  for (auto &df : companion_dfs) {
    const auto type = df->GetFileType();
    const bool last_used =
      SelectLastUsed(*df, Profile::GetLastStorePath(type));
    if (has_profile && (!last_used || !same_profile ||
                        Profile::NeedsStoreFile(profile, type)))
      SelectFileLike(*df, profile);
  }

  if (!has_profile || !SelectLegacyPlane(*plane_df, profile))
    SelectDevicePlane(*plane_df, *companion_dfs[DEVICE_COMPANION]);

  /* the rows that UpdateRowVisibility() shows */
  const bool has_choice = HasChoice(*profile_df) ||
    (!BringsDataPath(*profile_df) &&
     (HasChoice(*plane_df) ||
      std::any_of(companion_dfs.begin(), companion_dfs.end(),
                  [](const auto &df){ return HasChoice(*df); })));
  if (!has_choice) {
    /* skip this dialog if there is nothing to choose from */
    if (!has_profile) {
      /* no profile exists yet: create default profile */
      Profile::SetFiles(nullptr);
      return true;
    }

    if (profile_given)
      return true;

    const auto path = profile_df->GetValue();
    if (ProfileFileHasPassword(path) == TriState::FALSE &&
        SelectProfile(path))
      return true;
  }

  CompanionFields companion_fields;
  for (std::size_t i = 0; i < N_COMPANIONS; ++i)
    companion_fields[i] = companion_dfs[i].release();

  /* show the dialog */
  const DialogLook &look = UIGlobals::GetDialogLook();
  TWidgetDialog<TwoWidgets> dialog(WidgetDialog::Full{},
                                   UIGlobals::GetMainWindow(),
                                   UIGlobals::GetDialogLook(),
                                   nullptr);

  dialog.SetWidget(std::make_unique<LogoQuitWidget>(look.button, dialog,
                                                    look.dark_mode, look.background_color),
                   std::make_unique<StartupWidget>(look, dialog,
                                                   profile_df.release(),
                                                   companion_fields,
                                                   plane_df.release()));

  return dialog.ShowModal() == mrOK;
}
