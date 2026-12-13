// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Device/Features.hpp"
#include "KeyStore.hpp"
#include "Map.hpp"
#include "util/CharUtil.hxx"

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

namespace Profile {

struct KeyOwner {
  std::string_view key;
  Store store;
};

/**
 * On-disk key names, sorted for binary search.
 */
static constexpr KeyOwner key_owners[] = {
  {"AATMinTime", Store::PROFILE},
  {"AATTimeMargin", Store::PROFILE},
  {"AbortTaskMode", Store::PROFILE},
  {"AccelerometerZero", Store::DEVICE},
  {"AcknowledgementTime", Store::PROFILE},
  {"AircraftSymbol", Store::PROFILE},
  {"AirfieldFileList", Store::REGION},
  {"AirspaceBlackOutline", Store::PROFILE},
  {"AirspaceColourDlgFont", Store::PROFILE},
  {"AirspaceFileList", Store::REGION},
  {"AirspaceFillMode", Store::PROFILE},
  {"AirspaceLabelSelection", Store::PROFILE},
  {"AirspacePressFont", Store::PROFILE},
  {"AirspaceShowNOTAMLabels", Store::PROFILE},
  {"AirspaceWarn", Store::PROFILE},
  {"AirspaceWarnDialog", Store::PROFILE},
  {"AltMargin", Store::PROFILE},
  {"AltitudeMode", Store::PROFILE},
  {"AltitudeUnit", Store::PILOT},
  {"AppAveNeedle", Store::PROFILE},
  {"AppAveThermalNeedle", Store::PROFILE},
  {"AppDialogStyle", Store::PROFILE},
  {"AppDialogTabStyle", Store::PROFILE},
  {"AppGaugeVarioAvgText", Store::PROFILE},
  {"AppGaugeVarioBallast", Store::PROFILE},
  {"AppGaugeVarioBugs", Store::PROFILE},
  {"AppGaugeVarioGross", Store::PROFILE},
  {"AppGaugeVarioMc", Store::PROFILE},
  {"AppGaugeVarioSpeedToFly", Store::PROFILE},
  {"AppIndLandable", Store::PROFILE},
  {"AppInfoBoxBorder", Store::PROFILE},
  {"AppInfoBoxColors", Store::PROFILE},
  {"AppInfoBoxTheme", Store::PROFILE},
  {"AppInverseInfoBox", Store::PROFILE},
  {"AppLandableRenderingScale", Store::PROFILE},
  {"AppScaleRunwayLength", Store::PROFILE},
  {"AppStatusMessageAlignment", Store::PROFILE},
  {"AppTextInputStyle", Store::PROFILE},
  {"AppUseSWLandablesRendering", Store::PROFILE},
  {"AudioVario2", Store::PROFILE},
  {"AutoAdvance", Store::PROFILE},
  {"AutoBugs", Store::PROFILE},
  {"AutoCloseFlarmDialog", Store::PROFILE},
  {"AutoLogger", Store::PROFILE},
  {"AutoMc", Store::SESSION},
  {"AutoMcMode", Store::PROFILE},
  {"AutoWind", Store::PROFILE},
  {"AutoZoom", Store::SESSION},
  {"AverEffTime", Store::PROFILE},
  {"BlockSpeedToFly", Store::PROFILE},
  {"BugsBallastFont", Store::PROFILE},
  {"CDIWindowFont", Store::PROFILE},
  {"ChecklistFile", Store::DEVICE},
  {"CircleZoom", Store::PROFILE},
  {"CirclingToCruiseModeSwitchThreshold", Store::PROFILE},
  {"CirclingZoomThreshold", Store::PROFILE},
  {"ClimbMapScale", Store::SESSION},
  {"ClipAlt", Store::PROFILE},
  {"CloudEnabled", Store::PILOT},
  {"CloudForwardToOGN", Store::PILOT},
  {"CloudHost", Store::PILOT},
  {"CloudKey", Store::PILOT},
  {"CloudOwnFlarmId", Store::DEVICE},
  {"CloudPort", Store::PILOT},
  {"CloudRoaming", Store::PILOT},
  {"CloudShowThermals", Store::PROFILE},
  {"CloudShowTraffic", Store::PROFILE},
  {"CoPilotName", Store::PILOT},
  {"ContestEnumLayout", Store::PROFILE},
  {"CrewWeightTemplate", Store::PILOT},
  {"CruiseMapScale", Store::SESSION},
  {"CruiseToCirclingModeSwitchThreshold", Store::PROFILE},
  {"CursorColorsInverted", Store::DEVICE},
  {"CursorSize", Store::DEVICE},
  {"CustomDPI", Store::DEVICE},
  {"DarkMode", Store::PROFILE},
  {"DetourCostMarker", Store::PROFILE},
  {"DeviceFile", Store::SESSION},
  {"DialogFont", Store::PROFILE},
  {"DisableAutoLogger", Store::PROFILE},
  {"DisclaimerAcknowledgedVersion", Store::SESSION},
  {"DisplayOrientation", Store::DEVICE},
  {"DisplayText", Store::PROFILE},
  {"DisplayTrackBearing", Store::PROFILE},
  {"DisplayType", Store::DEVICE},
  {"DisplayUp", Store::PROFILE},
  {"DistanceRingsEnabled", Store::PROFILE},
  {"DistanceUnit", Store::PILOT},
  {"DownloadAreaFilter", Store::REGION},
  {"DrawTerrain", Store::PROFILE},
  {"DrawTopology", Store::PROFILE},
  {"EdlAutoUpdate", Store::PROFILE},
  {"EnableArrivalAltitudeMapItem", Store::PROFILE},
  {"EnableExternalTriggerCruise", Store::DEVICE},
  {"EnableFLARMDisplay", Store::PROFILE},
  {"EnableFLARMGauge", Store::PROFILE},
  {"EnableFinalGlideBarMC0", Store::PROFILE},
  {"EnableFlightLogger", Store::PROFILE},
  {"EnableLocationMapItem", Store::PROFILE},
  {"EnableNMEALogger", Store::PROFILE},
  {"EnableNavBaroAltitude", Store::PROFILE},
  {"EnableThermalInformationMap", Store::PROFILE},
  {"EnableThermalProfile", Store::PROFILE},
  {"EnableVarioBar", Store::PROFILE},
  {"ExternalWind", Store::DEVICE},
  {"FAITriangleThreshold", Store::PROFILE},
  {"FadeTraffic", Store::PROFILE},
  {"FinalGlideBarDisplayMode", Store::PROFILE},
  {"FinalGlideTerrain", Store::PROFILE},
  {"FinishHeightRef", Store::PROFILE},
  {"FinishMinHeight", Store::PROFILE},
  {"FinishRadius", Store::PROFILE},
  {"FinishType", Store::PROFILE},
  {"FlarmFile", Store::PROFILE},
  {"FlarmLocation", Store::PROFILE},
  {"FlarmRadarAutoZoom", Store::PROFILE},
  {"FlarmRadarNorthUp", Store::PROFILE},
  {"FlarmRadarSideData", Store::PROFILE},
  {"FlarmRadarZoom", Store::SESSION},
  {"FlarmSpokenAlerts", Store::PROFILE},
  {"FriendsBlue", Store::PILOT},
  {"FriendsGreen", Store::PILOT},
  {"FriendsMagenta", Store::PILOT},
  {"FriendsYellow", Store::PILOT},
  {"FullScreen", Store::DEVICE},
  {"GDL90HorizontalRange", Store::DEVICE},
  {"GDL90UseSystemUtcDate", Store::DEVICE},
  {"GDL90VerticalRange", Store::DEVICE},
  {"GliderScreenPosition", Store::PROFILE},
  {"HapticFeedback", Store::DEVICE},
  {"HideQuickGuideDialogOnStartup", Store::SESSION},
  {"HideRadarStaleWarning", Store::SESSION},
  {"HomeLocation", Store::REGION},
  {"HomeWaypoint", Store::REGION},
  {"IgnoreNMEAChecksum", Store::DEVICE},
  {"InfoBoxAreaStretch", Store::DEVICE},
  {"InfoBoxGeometry", Store::PROFILE},
  {"InfoBoxTitleScale", Store::PROFILE},
  {"InfoWindowFont", Store::PROFILE},
  {"InputFile", Store::DEVICE},
  {"LanguageFile", Store::PILOT},
  {"LastProfile", Store::SESSION},
  {"LastSeenNewsVersion", Store::SESSION},
  {"LatLonUnits", Store::PILOT},
  {"LiftUnit", Store::PILOT},
  {"LiveTrack24AskStatus", Store::PILOT},
  {"LiveTrack24DeviceID", Store::DEVICE},
  {"LiveTrack24Enabled", Store::PILOT},
  {"LiveTrack24Password", Store::PILOT},
  {"LiveTrack24Privacy", Store::PILOT},
  {"LiveTrack24Server", Store::PILOT},
  {"LiveTrack24Username", Store::PILOT},
  {"LocalTimeSource", Store::DEVICE},
  {"LoctomeAskStatus", Store::PILOT},
  {"LoctomeDeviceID", Store::DEVICE},
  {"LoctomeEnabled", Store::PILOT},
  {"LoctomePassword", Store::PILOT},
  {"LoctomePrivacy", Store::PILOT},
  {"LoctomeTrackingInterval", Store::PILOT},
  {"LoctomeTrackingVehicleName", Store::DEVICE},
  {"LoctomeTrackingVehicleType", Store::DEVICE},
  {"LoctomeUsername", Store::PILOT},
  {"LoggerID", Store::DEVICE},
  {"LoggerTimeStepCircling", Store::PROFILE},
  {"LoggerTimeStepCruise", Store::PROFILE},
  {"MacCreadySTFIAS", Store::PROFILE},
  {"MapFile", Store::REGION},
  {"MapLabelFont", Store::PROFILE},
  {"MapLabelImportantFont", Store::PROFILE},
  {"MapShiftBias", Store::PROFILE},
  {"MapWaypointIconScale", Store::PROFILE},
  {"MapWindowBoldFont", Store::PROFILE},
  {"MapWindowFont", Store::PROFILE},
  {"MassUnit", Store::PILOT},
  {"MasterAudioVolume", Store::DEVICE},
  {"MaxAutoZoomDistance", Store::PROFILE},
  {"MenuTimeout", Store::PROFILE},
  {"MosmixForecast", Store::SESSION},
  {"MosmixForecastTemperature", Store::PROFILE},
  {"MosmixLastFetch", Store::SESSION},
  {"MosmixManualEntry", Store::SESSION},
  {"NOTAMApiUrl", Store::PILOT},
  {"NOTAMEnabled", Store::PROFILE},
  {"NOTAMHiddenQCodes", Store::PROFILE},
  {"NOTAMMaxRadius", Store::PROFILE},
  {"NOTAMRadius", Store::PROFILE},
  {"NOTAMRefreshInterval", Store::PROFILE},
  {"NOTAMShowIFR", Store::PROFILE},
  {"NOTAMShowOnlyEffective", Store::PROFILE},
  {"NavigateNearest", Store::PROFILE},
  {"NettoSpeed", Store::PROFILE},
  {"NoPositionTargetDistanceRing", Store::PROFILE},
  {"OLCRules", Store::PROFILE},
  {"OnlineTrafficMapMode", Store::PROFILE},
  {"OrientationCircling", Store::PROFILE},
  {"OrientationCruise", Store::PROFILE},
  {"PCMetFtpPassword", Store::PILOT},
  {"PCMetFtpUsername", Store::PILOT},
  {"PCMetPassword", Store::PILOT},
  {"PCMetUsername", Store::PILOT},
  {"PEVStartWaitTime", Store::PROFILE},
  {"PEVStartWindow", Store::PROFILE},
  {"PagesDistinctZoom", Store::PROFILE},
  {"Password", Store::PROFILE},
  {"PilotFile", Store::SESSION},
  {"PilotName", Store::PILOT},
  {"PlanePath", Store::DEVICE},
  {"PolarDegradation", Store::PROFILE},
  {"PredictContest", Store::PROFILE},
  {"PredictWindDrift", Store::PROFILE},
  {"Pressure", Store::PILOT},
  {"RaspAutoUpdate", Store::PROFILE},
  {"RaspContours", Store::PROFILE},
  {"RaspFile", Store::REGION},
  {"RaspLayerOpacity", Store::PROFILE},
  {"ReachPolarMode", Store::PROFILE},
  {"RegionFile", Store::SESSION},
  {"RepetitiveSound", Store::PROFILE},
  {"RepositoryAutoUpdate", Store::DEVICE},
  {"RiskGamma", Store::PROFILE},
  {"RotationUnit", Store::PILOT},
  {"RoutePlannerAllowClimb", Store::PROFILE},
  {"RoutePlannerMode", Store::PROFILE},
  {"RoutePlannerUseCeiling", Store::PROFILE},
  {"SafetyAltitudeArrival", Store::PROFILE},
  {"SafetyAltitudeTerrain", Store::PROFILE},
  {"SafetyMacCready", Store::PROFILE},
  {"SetSystemTimeFromGPS", Store::DEVICE},
  {"Show95PercentRuleHelpers", Store::PROFILE},
  {"ShowFAITriangleAreas", Store::PROFILE},
  {"ShowMenuButton", Store::PROFILE},
  {"ShowQuickMenuButton", Store::PROFILE},
  {"ShowZoomButton", Store::PROFILE},
  {"SkyLinesNearTrafficEnabled", Store::PILOT},
  {"SkyLinesRoaming", Store::PILOT},
  {"SkyLinesTrackingEnabled", Store::PILOT},
  {"SkyLinesTrackingInterval", Store::PILOT},
  {"SkyLinesTrackingKey", Store::PILOT},
  {"SkyLinesTrafficEnabled", Store::PILOT},
  {"SkyLinesTrafficMapMode", Store::PROFILE},
  {"SkySightAutoUpdate", Store::PROFILE},
  {"SkySightEmail", Store::PILOT},
  {"SkySightPassword", Store::PILOT},
  {"SkySightRegion", Store::REGION},
  {"SkySightSelectedLayers", Store::PROFILE},
  {"SkysightEmail", Store::PILOT},
  {"SkysightPassword", Store::PILOT},
  {"SkysightRegion", Store::REGION},
  {"SkysightSelectedLayers", Store::PROFILE},
  {"SlopeShading", Store::PROFILE},
  {"SlopeShadingType", Store::PROFILE},
  {"SnailTrail", Store::PROFILE},
  {"SnailType", Store::PROFILE},
  {"SnailWidthScale", Store::PROFILE},
  {"SoaringScoringAccessExpiry", Store::PILOT},
  {"SoaringScoringAccessToken", Store::PILOT},
  {"SoaringScoringAutomaticUpload", Store::PILOT},
  {"SoundDeadband", Store::PROFILE},
  {"SoundModes", Store::PROFILE},
  {"SoundTask", Store::PROFILE},
  {"SoundVolume", Store::DEVICE},
  {"SpeedCommandSwitch", Store::DEVICE},
  {"SpeedUnit", Store::PILOT},
  {"SpokenClimbRate", Store::PROFILE},
  {"StartHeightRef", Store::PROFILE},
  {"StartMaxHeight", Store::PROFILE},
  {"StartMaxHeightMargin", Store::PROFILE},
  {"StartMaxSpeed", Store::PROFILE},
  {"StartMaxSpeedMargin", Store::PROFILE},
  {"StartRadius", Store::PROFILE},
  {"StartType", Store::PROFILE},
  {"StartupMode", Store::SESSION},
  {"StatisticsFont", Store::PROFILE},
  {"StatusBar", Store::DEVICE},
  {"StratuxHorizontalRange", Store::DEVICE},
  {"StratuxVerticalRange", Store::DEVICE},
  {"TAPosition", Store::PROFILE},
  {"TaskMacCready", Store::PROFILE},
  {"TaskSpeedUnit", Store::PILOT},
  {"TaskType", Store::PROFILE},
  {"TeamCodeFont", Store::PROFILE},
  {"TeamcodeRefWaypoint", Store::REGION},
  {"TemperatureUnit", Store::PILOT},
  {"TerrainBrightness", Store::PROFILE},
  {"TerrainContours", Store::PROFILE},
  {"TerrainContrast", Store::PROFILE},
  {"TerrainRamp", Store::PROFILE},
  {"TimeZone", Store::REGION},
  {"TitleWindowFont", Store::PROFILE},
  {"TrackingInterval", Store::PILOT},
  {"TrackingVehicleName", Store::DEVICE},
  {"TrackingVehicleType", Store::DEVICE},
  {"TrailDrift", Store::PROFILE},
  {"TrailFade", Store::PROFILE},
  {"TurnBackMarkerEnabled", Store::PROFILE},
  {"TurningReach", Store::PROFILE},
  {"TurnpointRadius", Store::PROFILE},
  {"TurnpointType", Store::PROFILE},
  {"UIScale", Store::DEVICE},
  {"UTCOffset", Store::REGION},
  {"UTCOffsetSigned", Store::REGION},
  {"UseFinalGlideDisplayMode", Store::PROFILE},
  {"UserLevel", Store::PILOT},
  {"UserRepositoriesList", Store::DEVICE},
  {"VarioDeadBandEnabled", Store::PROFILE},
  {"VarioDeadBandMax", Store::PROFILE},
  {"VarioDeadBandMin", Store::PROFILE},
  {"VarioGauge", Store::PROFILE},
  {"VarioMaxFrequency", Store::PROFILE},
  {"VarioMaxPeriod", Store::PROFILE},
  {"VarioMinFrequency", Store::PROFILE},
  {"VarioMinPeriod", Store::PROFILE},
  {"VarioSoundSwitchingMode", Store::PROFILE},
  {"VarioZeroFrequency", Store::PROFILE},
  {"ViewingDistance", Store::DEVICE},
  {"WPFileList", Store::REGION},
  {"WarnTime", Store::PROFILE},
  {"WatchedWPFileList", Store::REGION},
  {"WaveAssistant", Store::PROFILE},
  {"WayPointLabelSelection", Store::PROFILE},
  {"WayPointLabelStyle", Store::PROFILE},
  {"WaypointArrivalHeightDisplay", Store::PROFILE},
  {"WeGlideAccessExpiry", Store::PILOT},
  {"WeGlideAccessToken", Store::PILOT},
  {"WeGlideAutomaticUpload", Store::PILOT},
  {"WeGlideDeclareLogger", Store::PILOT},
  {"WeGlideDownloadDeclared", Store::PILOT},
  {"WeGlideEnabled", Store::PILOT},
  {"WeGlidePilotBirthDate", Store::PILOT},
  {"WeGlidePilotID", Store::PILOT},
  {"WeGlideRefreshToken", Store::PILOT},
  {"WeGlideUserId", Store::PILOT},
  {"WeatherStations", Store::REGION},
  {"WindArrowStyle", Store::PROFILE},
  {"WingLoadingUnit", Store::PILOT},
  {"XCThermAutoSwitch", Store::PROFILE},
  {"XCThermEmail", Store::PILOT},
  {"XCThermModel", Store::PROFILE},
  {"XCThermParameter", Store::PROFILE},
  {"XCThermPassword", Store::PILOT},
  {"XCThermSelectedLayersCh", Store::PROFILE},
  {"XCThermSelectedLayersUk", Store::PROFILE},
  {"XCThermVerticalWindAGL", Store::PROFILE},
  {"XCThermWaveHeight", Store::PROFILE},
};

static constexpr bool
IsStrictlySorted() noexcept
{
  for (std::size_t i = 1; i < std::size(key_owners); ++i)
    if (!(key_owners[i - 1].key < key_owners[i].key))
      return false;

  return true;
}

static_assert(IsStrictlySorted(), "GetKeyStore() does a binary search");

[[gnu::pure]]
static bool
EndsWithDigit(std::string_view key) noexcept
{
  return !key.empty() && IsDigitASCII(key.back());
}

/**
 * The device list: "PortPath", "Port2BaudRate", "DeviceA" and the
 * legacy "SpeedIndex", "Speed2Index" (see Profile/DeviceConfig.cpp).
 */
[[gnu::pure]]
static bool
IsDeviceListKey(std::string_view key) noexcept
{
  /* every key named "Port..." is a setting of a device slot, of
     which DeviceConfig.cpp has many; a new key that is not must
     not start with "Port" */
  if (key.starts_with("Port"))
    return true;

  if (key.size() == 7 && key.starts_with("Device"))
    return key.back() >= 'A' && key.back() < char('A' + NUMDEV);

  if (key.starts_with("Speed") && key.ends_with("Index")) {
    const auto middle = key.substr(5, key.size() - 10);
    return std::all_of(middle.begin(), middle.end(), IsDigitASCII);
  }

  return false;
}

[[gnu::pure]]
static bool
IsPageKey(std::string_view key) noexcept
{
  return key.size() > 4 && key.starts_with("Page") &&
    IsDigitASCII(key[4]);
}

/**
 * The forecast time a weather page was left at, "Page3RaspTime" (see
 * Profile/PageProfile.cpp): moves whenever the pilot looks ahead.
 */
[[gnu::pure]]
static bool
IsPageForecastTimeKey(std::string_view key) noexcept
{
  return IsPageKey(key) && key.ends_with("Time");
}

/**
 * Pages, InfoBox sets and the per-class airspace settings.
 */
[[gnu::pure]]
static bool
IsNumberedLookKey(std::string_view key) noexcept
{
  if (key.starts_with("InfoBoxPanel"))
    return true;

  if (IsPageKey(key))
    return true;

  return EndsWithDigit(key) && key.starts_with("Airspace");
}

std::optional<Store>
GetKeyStore(std::string_view key) noexcept
{
  const auto i = std::lower_bound(std::begin(key_owners),
                                  std::end(key_owners), key,
                                  [](const KeyOwner &a, std::string_view b){
                                    return a.key < b;
                                  });
  if (i != std::end(key_owners) && i->key == key)
    return i->store;

  if (IsDeviceListKey(key))
    return Store::DEVICE;

  if (IsPageForecastTimeKey(key))
    return Store::SESSION;

  if (IsNumberedLookKey(key))
    return Store::PROFILE;

  return std::nullopt;
}

static void
LoadStore(ProfileMap &map, const StoreImage &source, Store store,
          bool owned_only) noexcept
{
  for (const auto &[key, value] : *source.image) {
    if (source.IsNative(key))
      continue;

    if (owned_only && GetKeyStore(key) != store)
      continue;

    map.Set(key, value.c_str());
  }
}

void
LoadStores(ProfileMap &map, const StoreImages &images) noexcept
{
  /* every file is read completely, local files after shared ones;
     then the owner of each key has the last word */
  for (const bool owned_only : {false, true})
    for (std::size_t i = 0; i < images.size(); ++i)
      LoadStore(map, images[i], Store(i), owned_only);
}

[[gnu::pure]]
static bool
ExistsInAny(const StoreImages &images, std::string_view key) noexcept
{
  return std::any_of(images.begin(), images.end(), [key](const auto &i){
    return i.image->Exists(key);
  });
}

bool
BelongsTo(const StoreImages &images, Store store,
          std::string_view key) noexcept
{
  if (const auto owner = GetKeyStore(key))
    return *owner == store;

  return images[std::size_t(store)].image->Exists(key) ||
    (store == Store::PROFILE && !ExistsInAny(images, key));
}

static void
SyncStore(const StoreImage &target, const ProfileMap &map, Store store,
          const StoreImages &images) noexcept
{
  auto &image = *target.image;
  std::vector<std::string> remove;
  for (const auto &[key, value] : image) {
    if (target.IsNative(key))
      continue;

    if (!map.Exists(key))
      remove.push_back(key);
  }

  for (const auto &key : remove)
    image.Remove(key);

  for (const auto &[key, value] : map) {
    if (target.IsNative(key))
      continue;

    if (BelongsTo(images, store, key))
      image.Set(key, value.c_str());
  }
}

void
SyncStores(const StoreImages &images, const ProfileMap &map) noexcept
{
  for (std::size_t i = 0; i < images.size(); ++i)
    SyncStore(images[i], map, Store(i), images);
}

/**
 * Does this key of the given store's image belong to another store
 * whose image has it already?
 */
[[gnu::pure]]
static bool
IsMovedKey(const StoreImages &images, std::size_t store,
           std::string_view key) noexcept
{
  const auto &holder = images[store];
  if (holder.IsNative(key))
    return false;

  const auto owner = GetKeyStore(key);
  return owner && std::size_t(*owner) != store &&
    images[std::size_t(*owner)].image->Exists(key);
}

bool
HasMovedKeys(const StoreImages &images) noexcept
{
  for (std::size_t i = 0; i < images.size(); ++i)
    for (const auto &[key, value] : *images[i].image)
      if (IsMovedKey(images, i, key))
        return true;

  return false;
}

void
DropMovedKeys(const StoreImages &images) noexcept
{
  for (std::size_t i = 0; i < images.size(); ++i) {
    std::vector<std::string> remove;
    for (const auto &[key, value] : *images[i].image)
      if (IsMovedKey(images, i, key))
        remove.push_back(key);

    for (const auto &key : remove)
      images[i].image->Remove(key);
  }
}

} // namespace Profile
