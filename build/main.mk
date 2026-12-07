# Product name (default: XCSoar, can be overridden via PRODUCT_NAME variable)
PRODUCT_NAME ?= XCSoar

ifeq ($(HAVE_POSIX),y)
PROGRAM_NAME = $(shell echo $(PRODUCT_NAME) | tr '[:upper:]' '[:lower:]')
else
PROGRAM_NAME = $(PRODUCT_NAME)
endif

DIALOG_SOURCES = \
	$(SRC)/Dialogs/Inflate.cpp \
	$(SRC)/Dialogs/InternalLink.cpp \
	$(SRC)/Dialogs/VhfLink.cpp \
	$(SRC)/Dialogs/Message.cpp \
	$(SRC)/Dialogs/LockScreen.cpp \
	$(SRC)/Dialogs/Error.cpp \
	$(SRC)/Dialogs/ListPicker.cpp \
	$(SRC)/Dialogs/ProgressDialog.cpp \
	$(SRC)/Dialogs/CoDialog.cpp \
	$(SRC)/Dialogs/JobDialog.cpp \
	$(SRC)/Dialogs/WidgetDialog.cpp \
	$(SRC)/Dialogs/FileManager.cpp \
	$(SRC)/Dialogs/DataManagement/DataManagement.cpp \
	$(SRC)/Dialogs/DataManagement/ExportFlightsPanel.cpp \
	$(SRC)/Dialogs/DataManagement/BackupRestorePanel.cpp \
	$(SRC)/Dialogs/DataManagement/ImportDataPanel.cpp \
	$(SRC)/Dialogs/DataManagement/AdvancedFileExplorer.cpp \
	$(SRC)/Dialogs/DataManagement/StorageLocationPickerDialog.cpp \
	$(SRC)/io/TarBackup.cpp \
	$(SRC)/io/BackupPaths.cpp \
	$(SRC)/IGC/FlightTimes.cpp \
	$(SRC)/IGC/IgcMetaCache.cpp \
	$(SRC)/Dialogs/Device/PortDataField.cpp \
	$(SRC)/Dialogs/Device/PortPicker.cpp \
	$(SRC)/Dialogs/Device/DeviceEditWidget.cpp \
	$(SRC)/Dialogs/Device/DeviceListDialog.cpp \
	$(SRC)/Dialogs/Device/PortMonitor.cpp \
	$(SRC)/Dialogs/Device/ManageCAI302Dialog.cpp \
	$(SRC)/Dialogs/Device/ManageACDDialog.cpp \
	$(SRC)/Dialogs/Device/CAI302/UnitsEditor.cpp \
	$(SRC)/Dialogs/Device/CAI302/WaypointUploader.cpp \
	$(SRC)/Dialogs/Device/ManageFlarmDialog.cpp \
	$(SRC)/Dialogs/Device/BlueFly/BlueFlyConfigurationDialog.cpp \
	$(SRC)/Dialogs/Device/Stratux/ConfigurationDialog.cpp \
	$(SRC)/Dialogs/Device/GDL90/ConfigurationDialog.cpp \
	$(SRC)/Dialogs/Device/ManageI2CPitotDialog.cpp \
	$(SRC)/Dialogs/Device/LX/ManageLXNAVVarioDialog.cpp \
	$(SRC)/Dialogs/Device/LX/LXNAVVarioConfigWidget.cpp \
	$(SRC)/Dialogs/Device/LX/ManageNanoDialog.cpp \
	$(SRC)/Dialogs/Device/LX/NanoConfigWidget.cpp \
	$(SRC)/Dialogs/Device/LX/ManageLX16xxDialog.cpp \
	$(SRC)/Dialogs/Device/Vega/VegaParametersWidget.cpp \
	$(SRC)/Dialogs/Device/Vega/VegaConfigurationDialog.cpp \
	$(SRC)/Dialogs/Device/Vega/VegaDemoDialog.cpp \
	$(SRC)/Dialogs/Device/Vega/SwitchesDialog.cpp \
	$(SRC)/Dialogs/Device/FLARM/ConfigWidget.cpp \
	$(SRC)/Dialogs/Device/FLARM/RangeConfigWidget.cpp \
	$(SRC)/Dialogs/Device/FLARM/RangePlot.cpp \
	$(SRC)/Dialogs/Device/FLARM/RangeStatisticsDialog.cpp \
	$(SRC)/Dialogs/MapItemListDialog.cpp \
	$(SRC)/Dialogs/MapItemListSettingsDialog.cpp \
	$(SRC)/Dialogs/MapItemListSettingsPanel.cpp \
	$(SRC)/Dialogs/ColorListDialog.cpp \
	$(SRC)/Dialogs/Airspace/dlgAirspace.cpp \
	$(SRC)/Dialogs/Airspace/dlgAirspaceDetails.cpp \
	$(SRC)/Dialogs/Airspace/AirspaceList.cpp \
	$(SRC)/Dialogs/Airspace/AirspaceCRendererSettingsDialog.cpp \
	$(SRC)/Dialogs/Airspace/AirspaceCRendererSettingsPanel.cpp \
	$(SRC)/Dialogs/Airspace/dlgAirspaceWarnings.cpp \
	$(if $(filter y,$(HAVE_HTTP)),$(SRC)/Dialogs/Airspace/NOTAMList.cpp) \
	$(SRC)/Dialogs/Settings/InfoBoxAreaStretchWidget.cpp \
	$(SRC)/Dialogs/Settings/WindSettingsPanel.cpp \
	$(SRC)/Dialogs/Settings/WindSettingsDialog.cpp \
	$(SRC)/Dialogs/Settings/dlgBasicSettings.cpp \
	$(SRC)/Dialogs/Settings/dlgConfiguration.cpp \
	$(SRC)/Dialogs/Settings/dlgConfigInfoboxes.cpp \
	$(SRC)/Dialogs/Traffic/TrafficList.cpp \
	$(SRC)/Dialogs/Traffic/FlarmTrafficDetails.cpp \
	$(SRC)/Dialogs/Traffic/TeamCodeDialog.cpp \
	$(SRC)/Dialogs/dlgAnalysis.cpp \
	$(SRC)/Dialogs/dlgChecklist.cpp \
	$(SRC)/Dialogs/ProfileListDialog.cpp \
	$(SRC)/Dialogs/Plane/PlaneListDialog.cpp \
	$(SRC)/Dialogs/Plane/PlaneDetailsDialog.cpp \
	$(SRC)/Dialogs/Plane/WeGlideTypePicker.cpp \
	$(SRC)/Dialogs/Plane/PlanePolarDialog.cpp \
	$(SRC)/Dialogs/Plane/PolarShapeEditWidget.cpp \
	$(SRC)/Dialogs/DataField.cpp \
	$(SRC)/Dialogs/ComboPicker.cpp \
	$(SRC)/Dialogs/InfoBoxPicker.cpp \
	$(SRC)/Dialogs/InfoBoxGroupPicker.cpp \
	$(SRC)/Dialogs/FilePicker.cpp \
	$(SRC)/Dialogs/EmptyDownloadList.cpp \
	$(SRC)/Dialogs/MultiFilePicker.cpp \
	$(SRC)/Dialogs/HelpDialog.cpp \
	$(SRC)/Dialogs/WifiDialog.cpp \
	$(SRC)/Dialogs/dlgInfoBoxAccess.cpp \
	$(SRC)/Dialogs/ReplayDialog.cpp \
	$(SRC)/Dialogs/dlgSimulatorPrompt.cpp \
	$(SRC)/Dialogs/SimulatorPromptWindow.cpp \
	$(SRC)/Dialogs/StartupDialog.cpp \
	$(SRC)/Dialogs/ProfilePasswordDialog.cpp \
	\
	$(SRC)/Dialogs/dlgStatus.cpp \
	$(SRC)/Dialogs/StatusPanels/StatusPanel.cpp \
	$(SRC)/Dialogs/StatusPanels/FlightStatusPanel.cpp \
	$(SRC)/Dialogs/StatusPanels/SystemStatusPanel.cpp \
	$(SRC)/Dialogs/StatusPanels/TaskStatusPanel.cpp \
	$(SRC)/Dialogs/StatusPanels/RulesStatusPanel.cpp \
	$(SRC)/Dialogs/StatusPanels/TimesStatusPanel.cpp \
	\
	$(SRC)/Dialogs/Waypoint/WaypointInfoWidget.cpp \
	$(SRC)/Dialogs/Waypoint/WaypointCommandsWidget.cpp \
	$(SRC)/Dialogs/Waypoint/dlgWaypointDetails.cpp \
	$(SRC)/Dialogs/Waypoint/dlgWaypointFilter.cpp \
	$(SRC)/Dialogs/Waypoint/Manager.cpp \
	$(SRC)/Dialogs/Waypoint/dlgWaypointEdit.cpp \
	$(SRC)/Dialogs/Waypoint/WaypointList.cpp \
	$(SRC)/Dialogs/Waypoint/GetWaypointReachability.cpp \
	$(SRC)/Dialogs/Waypoint/NearestWaypoint.cpp \
	\
	$(SRC)/Dialogs/Settings/Panels/AirspaceConfigPanel.cpp \
	$(if $(filter y,$(HAVE_HTTP)),$(SRC)/Dialogs/Settings/Panels/NOTAMConfigPanel.cpp) \
	$(if $(filter y,$(HAVE_HTTP)),$(SRC)/Dialogs/NOTAM/NOTAMMessageListener.cpp) \
	$(SRC)/Dialogs/Settings/Panels/GaugesConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/MapOverlaysConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/TrafficConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/DisplayConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/VarioConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/GlideComputerConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/WindConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/InfoBoxesConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/InterfaceConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/LayoutConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/LoggerConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/MapDisplayConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/NetworkConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/PagesConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/RaspConfigPanel.cpp \
	$(if $(filter y,$(HAVE_HTTP)),$(SRC)/Dialogs/Settings/Panels/SkySightConfigPanel.cpp) \
	$(SRC)/Dialogs/Settings/Panels/RouteConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/SafetyFactorsConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/SiteConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/SymbolsConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/TaskRulesConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/TaskDefaultsConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/ScoringConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/TerrainDisplayConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/UnitsConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/TimeConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/WaypointDisplayConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/WeatherConfigPanel.cpp \
	$(if $(filter y,$(HAVE_HTTP)),$(SRC)/Dialogs/Settings/Panels/PCMetConfigPanel.cpp) \
	$(if $(filter y,$(HAVE_HTTP)),$(SRC)/Dialogs/Settings/Panels/XCThermConfigPanel.cpp) \
	$(SRC)/Dialogs/Settings/Panels/WeGlideConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/SoaringScoringConfigPanel.cpp \
	\
	$(SRC)/Dialogs/Task/Widgets/ObservationZoneEditWidget.cpp \
	$(SRC)/Dialogs/Task/Widgets/CylinderZoneEditWidget.cpp \
	$(SRC)/Dialogs/Task/Widgets/LineSectorZoneEditWidget.cpp \
	$(SRC)/Dialogs/Task/Widgets/SectorZoneEditWidget.cpp \
	$(SRC)/Dialogs/Task/Widgets/KeyholeZoneEditWidget.cpp \
	$(SRC)/Dialogs/Task/Manager/TaskMapButtonRenderer.cpp \
	$(SRC)/Dialogs/Task/Manager/TaskManagerDialog.cpp \
	$(SRC)/Dialogs/Task/Manager/TaskClosePanel.cpp \
	$(SRC)/Dialogs/Task/Manager/TaskEditPanel.cpp \
	$(SRC)/Dialogs/Task/Manager/TaskPropertiesPanel.cpp \
	$(SRC)/Dialogs/Task/Manager/TaskMiscPanel.cpp \
	$(SRC)/Dialogs/Task/Manager/TaskActionsPanel.cpp \
	$(SRC)/Dialogs/Task/Manager/TaskListPanel.cpp \
	$(SRC)/Dialogs/Task/Manager/WeGlideTasksPanel.cpp \
	$(SRC)/Dialogs/Task/Manager/WeGlidePanel.cpp \
	$(SRC)/Dialogs/Task/Manager/SoaringScoringTasksPanel.cpp \
	$(SRC)/Dialogs/Task/OptionalStartsDialog.cpp \
	$(SRC)/Dialogs/Task/TaskPointDialog.cpp \
	$(SRC)/Dialogs/Task/MutateTaskPointDialog.cpp \
	$(SRC)/Dialogs/Task/dlgTaskHelpers.cpp \
	$(SRC)/Dialogs/Task/TargetDialog.cpp \
	$(SRC)/Dialogs/Task/AlternatesListDialog.cpp \
	\
	$(SRC)/Dialogs/NumberEntry.cpp \
	$(SRC)/Dialogs/TextEntry.cpp \
	$(SRC)/Dialogs/KnobTextEntry.cpp \
	$(SRC)/Dialogs/TouchTextEntry.cpp \
	$(SRC)/Dialogs/TimeEntry.cpp \
	$(SRC)/Dialogs/DateEntry.cpp \
	$(SRC)/Dialogs/GeoPointEntry.cpp \
	$(SRC)/Dialogs/Weather/WeatherDialog.cpp \
	$(SRC)/Dialogs/Weather/WeatherOverlayDraft.cpp \
	$(SRC)/Dialogs/Weather/RASPDialog.cpp \
	$(SRC)/Dialogs/dlgCredits.cpp \
	$(SRC)/Dialogs/dlgQuickGuide.cpp \
	$(SRC)/Dialogs/dlgGestureHelp.cpp \
	$(SRC)/Dialogs/dlgQuickMenu.cpp

ifeq ($(HAVE_PCM_PLAYER),y)
DIALOG_SOURCES += \
	$(SRC)/Dialogs/Settings/Panels/AudioConfigPanel.cpp
endif

ifeq ($(HAVE_HTTP),y)
DIALOG_SOURCES += \
	$(SRC)/Dialogs/Settings/DeviceSignIn.cpp \
	$(SRC)/Dialogs/Settings/SoaringScoringDeviceSignIn.cpp \
	$(SRC)/net/client/SoaringScoring/Account.cpp \
	$(SRC)/Dialogs/Settings/WeGlideDeviceSignIn.cpp \
	$(SRC)/Dialogs/Weather/XCThermDialog.cpp \
	$(SRC)/Dialogs/Weather/WeatherCredentialGateWidget.cpp \
	$(SRC)/Dialogs/Weather/MosmixTemperature.cpp \
	$(SRC)/Dialogs/Weather/PCMetDialog.cpp \
	$(SRC)/Dialogs/Weather/NOAAList.cpp \
	$(SRC)/Dialogs/Weather/NOAADetails.cpp
endif

ifeq ($(HAVE_HTTP),y)
DIALOG_SOURCES += \
	$(SRC)/Dialogs/Weather/SkySightDialog.cpp
endif

XCSOAR_SOURCES := \
	$(IO_SRC_DIR)/MapFile.cpp \
	$(IO_SRC_DIR)/ConfiguredFile.cpp \
	$(IO_SRC_DIR)/DataFile.cpp \
	$(SRC)/Airspace/ProtectedAirspaceWarningManager.cpp \
	$(SRC)/Airspace/ActivePredicate.cpp \
	$(SRC)/Task/DefaultTask.cpp \
	$(SRC)/Task/MapTaskManager.cpp \
	$(SRC)/Task/ProtectedTaskManager.cpp \
	$(SRC)/Task/FileProtectedTaskManager.cpp \
	$(SRC)/Task/RoutePlannerGlue.cpp \
	$(SRC)/Task/ProtectedRoutePlanner.cpp \
	$(SRC)/Task/TaskStore.cpp \
	$(SRC)/Task/TypeStrings.cpp \
	$(SRC)/Task/ValidationErrorStrings.cpp \
	$(SRC)/Task/Summary.cpp \
	\
	$(SRC)/Radio/RadioFrequency.cpp \
	$(SRC)/Radio/TransponderCode.cpp \
	$(SRC)/Radio/TransponderMode.cpp \
	\
	$(SRC)/Engine/Navigation/TraceHistory.cpp \
	$(SRC)/Engine/Navigation/Aircraft.cpp \
	$(SRC)/Engine/Trace/Point.cpp \
	$(SRC)/Engine/Trace/Trace.cpp \
	$(SRC)/Engine/Trace/Vector.cpp \
	$(SRC)/Engine/Util/Gradient.cpp \
	$(SRC)/Engine/ThermalBand/ThermalBand.cpp \
	$(SRC)/Engine/ThermalBand/ThermalSlice.cpp \
	$(SRC)/Engine/ThermalBand/ThermalEncounterBand.cpp \
	$(SRC)/Engine/ThermalBand/ThermalEncounterCollection.cpp \
	$(SRC)/Engine/Observation/Store.cpp \
	$(SRC)/Observation/Publish.cpp \
	$(SRC)/DataFileLayout.cpp \
	$(SRC)/DataLayoutMigration.cpp \
	$(SRC)/HorizonWidget.cpp \
	$(SRC)/Renderer/TextRowRenderer.cpp \
	$(SRC)/Renderer/TwoTextRowsRenderer.cpp \
	$(SRC)/Renderer/HorizonRenderer.cpp \
	$(SRC)/Renderer/WarningRibbonRenderer.cpp \
	$(SRC)/Renderer/GradientRenderer.cpp \
	$(SRC)/Renderer/GlassRenderer.cpp \
	$(SRC)/Renderer/TransparentRendererCache.cpp \
	$(SRC)/Renderer/LabelBlock.cpp \
	$(SRC)/Renderer/TextInBox.cpp \
	$(SRC)/Renderer/TraceHistoryRenderer.cpp \
	$(SRC)/Renderer/ThermalBandRenderer.cpp \
	$(SRC)/Renderer/TaskProgressRenderer.cpp \
	$(SRC)/Renderer/ClimbPercentRenderer.cpp \
	$(SRC)/Renderer/RadarRenderer.cpp \
	\
	$(SRC)/Airspace/AirspaceGlue.cpp \
	$(SRC)/Airspace/AirspaceParser.cpp \
	$(SRC)/Airspace/AirspaceVisibility.cpp \
	$(SRC)/Airspace/AirspaceComputerSettings.cpp \
	$(SRC)/Airspace/NearestAirspace.cpp \
	$(SRC)/Renderer/AirspaceRendererSettings.cpp \
	$(SRC)/Renderer/GeoBitmapRenderer.cpp \
	\
	$(SRC)/Operation/PopupOperationEnvironment.cpp \
	$(SRC)/Operation/MessageOperationEnvironment.cpp \
	$(SRC)/Operation/VerboseOperationEnvironment.cpp \
	$(SRC)/Atmosphere/Pressure.cpp \
	$(SRC)/Atmosphere/AirDensity.cpp \
	$(SRC)/Atmosphere/CuSonde.cpp \
	$(SRC)/net/client/WeGlide/UploadIGCFile.cpp \
	$(SRC)/Plane/PlaneGlue.cpp \
	$(SRC)/Plane/PlaneFileGlue.cpp \
	$(SRC)/BallastDumpManager.cpp \
	$(SRC)/Logger/Settings.cpp \
	$(SRC)/Logger/Logger.cpp \
	$(SRC)/Logger/LoggerFRecord.cpp \
	$(SRC)/Logger/GRecord.cpp \
	$(SRC)/Logger/LoggerEPE.cpp \
	$(SRC)/Logger/LoggerImpl.cpp \
	$(SRC)/IGC/IGCFix.cpp \
	$(SRC)/IGC/IGCWriter.cpp \
	$(SRC)/IGC/IGCString.cpp \
	$(SRC)/IGC/Generator.cpp \
	$(SRC)/util/MD5.cpp \
	$(SRC)/system/OpenLink.cpp \
	$(SRC)/util/MarkdownParser.cpp \
	$(SRC)/util/UnescapeCString.cpp \
	$(SRC)/Logger/NMEALogger.cpp \
	$(SRC)/Logger/ExternalLogger.cpp \
	$(SRC)/Logger/FlightLogger.cpp \
	$(SRC)/Logger/GlueFlightLogger.cpp \
	$(SRC)/Replay/Replay.cpp \
	$(SRC)/Replay/IgcReplay.cpp \
	$(SRC)/Replay/NmeaReplay.cpp \
	$(SRC)/Replay/DemoReplay.cpp \
	$(SRC)/Replay/DemoReplayGlue.cpp \
	$(SRC)/Replay/TaskAutoPilot.cpp \
	$(SRC)/Replay/AircraftSim.cpp \
	$(SRC)/TeamCode/TeamCode.cpp \
	$(SRC)/TeamCode/Settings.cpp \
	$(SRC)/TeamActions.cpp \
	$(SRC)/Waypoint/WaypointList.cpp \
	$(SRC)/Waypoint/WaypointListBuilder.cpp \
	$(SRC)/Waypoint/WaypointFilter.cpp \
	$(SRC)/Waypoint/WaypointGlue.cpp \
	$(SRC)/Waypoint/SaveGlue.cpp \
	$(SRC)/Waypoint/LastUsed.cpp \
	$(SRC)/Waypoint/HomeGlue.cpp \
	$(SRC)/Waypoint/CupWriter.cpp \
	$(SRC)/Waypoint/Factory.cpp \
	\
	$(SRC)/CrossSection/AirspaceXSRenderer.cpp \
	$(SRC)/CrossSection/TerrainXSRenderer.cpp \
	$(SRC)/CrossSection/CrossSectionRenderer.cpp \
	$(SRC)/CrossSection/CrossSectionWindow.cpp \
	$(SRC)/CrossSection/CrossSectionWidget.cpp \
	\
	$(SRC)/Gauge/ThermalAssistantRenderer.cpp \
	$(SRC)/Gauge/ThermalAssistantWindow.cpp \
	$(SRC)/Gauge/BigThermalAssistantWindow.cpp \
	$(SRC)/Gauge/BigThermalAssistantWidget.cpp \
	$(SRC)/Gauge/FlarmTrafficWindow.cpp \
	$(SRC)/Gauge/BigTrafficWidget.cpp \
	$(SRC)/Gauge/GaugeFLARM.cpp \
	$(SRC)/Gauge/GaugeThermalAssistant.cpp \
	$(SRC)/Gauge/VarioSettings.cpp \
	$(SRC)/Gauge/TrafficSettings.cpp \
	$(SRC)/Gauge/GaugeVario.cpp \
	$(SRC)/Gauge/GlueGaugeVario.cpp \
	$(SRC)/Gauge/TaskView.cpp \
	$(SRC)/Gauge/LogoView.cpp \
	\
	$(SRC)/Waypoint/WaypointDetailsReader.cpp \
	$(SRC)/Menu/MenuData.cpp \
	$(SRC)/Menu/MenuBar.cpp \
	$(SRC)/Menu/Glue.cpp \
	$(SRC)/Menu/ButtonLabel.cpp \
	$(SRC)/Menu/ExpandMacros.cpp \
	$(SRC)/Menu/ShowButton.cpp \
	$(SRC)/Pan.cpp \
	$(SRC)/Input/InputConfig.cpp \
	$(SRC)/Input/InputDefaults.cpp \
	$(SRC)/Input/InputEvents.cpp \
	$(SRC)/Input/InputEventsActions.cpp \
	$(SRC)/Input/InputEventsDevice.cpp \
	$(SRC)/Input/InputEventsVega.cpp \
	$(SRC)/Input/InputEventsMap.cpp \
	$(SRC)/Input/InputEventsPage.cpp \
	$(SRC)/Input/InputEventsAirspace.cpp \
	$(SRC)/Input/InputEventsTask.cpp \
	$(SRC)/Input/InputEventsSettings.cpp \
	$(SRC)/Input/InputEventsThermalAssistant.cpp \
	$(SRC)/Input/InputEventsTraffic.cpp \
	$(SRC)/Input/InputEventsLua.cpp \
	$(SRC)/Input/InputQueue.cpp \
	$(SRC)/Input/InputLookup.cpp \
	$(SRC)/Input/InputKeys.cpp \
	$(SRC)/Input/InputParser.cpp \
	$(SRC)/Input/TaskEventObserver.cpp \
	$(SRC)/PageSettings.cpp \
	$(SRC)/PageOverlayTitle.cpp \
	$(SRC)/PageState.cpp \
	$(SRC)/PageActions.cpp \
	$(SRC)/StatusMessage.cpp \
	$(SRC)/PopupMessage.cpp \
	$(SRC)/Message.cpp \
	$(SRC)/LogFile.cpp \
	\
	$(SRC)/Geo/Geoid.cpp \
	$(SRC)/Projection/Projection.cpp \
	$(SRC)/Projection/WindowProjection.cpp \
	$(SRC)/Projection/CompareProjection.cpp \
	$(SRC)/Renderer/ChartRenderer.cpp \
	$(SRC)/Renderer/BackgroundRenderer.cpp \
	$(SRC)/Renderer/FAITriangleAreaRenderer.cpp \
	$(SRC)/Renderer/OZRenderer.cpp \
	$(SRC)/Renderer/TaskPointRenderer.cpp \
	$(SRC)/Renderer/TaskRenderer.cpp \
	$(SRC)/Renderer/AircraftRenderer.cpp \
	$(SRC)/Renderer/AirspaceRenderer.cpp \
	$(SRC)/Renderer/AirspaceRendererGL.cpp \
	$(SRC)/Renderer/AirspaceRendererOther.cpp \
	$(SRC)/Renderer/AirspaceLabelPlacement.cpp \
	$(SRC)/Renderer/AirspaceLabelList.cpp \
	$(SRC)/Renderer/AirspaceLabelRenderer.cpp \
	$(SRC)/Renderer/AirspaceListRenderer.cpp \
	$(SRC)/Renderer/AirspacePreviewRenderer.cpp \
	$(SRC)/Renderer/AirspaceWarningStatusRenderer.cpp \
	$(SRC)/Renderer/BestCruiseArrowRenderer.cpp \
	$(SRC)/Renderer/CompassRenderer.cpp \
	$(SRC)/Renderer/FinalGlideBarRenderer.cpp \
	$(SRC)/Renderer/VarioBarRenderer.cpp \
	$(SRC)/Renderer/MapItemListRenderer.cpp \
	$(SRC)/Renderer/OZPreviewRenderer.cpp \
	$(SRC)/Renderer/TrackLineRenderer.cpp \
	$(SRC)/Renderer/TurnBackMarkerRenderer.cpp \
	$(SRC)/Renderer/TrafficRenderer.cpp \
	$(SRC)/Renderer/TrailRenderer.cpp \
	$(SRC)/Renderer/UnitSymbolRenderer.cpp \
	$(SRC)/Renderer/WaypointListRenderer.cpp \
	$(SRC)/Renderer/WaypointIconRenderer.cpp \
	$(SRC)/Renderer/WaypointRenderer.cpp \
	$(SRC)/Renderer/WaypointRendererSettings.cpp \
	$(SRC)/Renderer/WaypointLabelList.cpp \
	$(SRC)/Renderer/WindArrowRenderer.cpp \
	$(SRC)/Renderer/NextArrowRenderer.cpp \
	$(SRC)/Renderer/WaveRenderer.cpp \
	$(SRC)/Projection/ChartProjection.cpp \
	$(SRC)/UIUtil/GestureManager.cpp \
	$(SRC)/UIUtil/TrackingGestureManager.cpp \
	$(SRC)/DrawThread.cpp \
	\
	$(SRC)/Weather/Rasp/RaspStore.cpp \
	$(SRC)/Weather/Rasp/RaspCache.cpp \
	$(SRC)/Weather/Rasp/RaspRenderer.cpp \
	$(SRC)/Weather/Rasp/ColorMap.cpp \
	$(SRC)/Weather/Rasp/RaspStyle.cpp \
	$(SRC)/Weather/Rasp/RaspStylesData.cpp \
	$(SRC)/Weather/Rasp/FieldControls.cpp \
	$(SRC)/Weather/Rasp/Configured.cpp \
	$(SRC)/Weather/Rasp/DownloadGlue.cpp \
	$(SRC)/Weather/MapOverlay/CursorBarLabels.cpp \
	$(SRC)/Weather/MapOverlay/InputEvents.cpp \
	$(SRC)/Weather/MapOverlay/ControlsFactory.cpp \
	$(SRC)/Weather/MapOverlay/ControlsWidget.cpp \
	$(SRC)/Weather/MapOverlay/TimePicker.cpp \
	$(SRC)/Weather/MapOverlay/WeatherSetupDialog.cpp \
	$(SRC)/Weather/MapOverlay/RaspControlsModel.cpp \
	$(SRC)/Weather/MapOverlay/XcthermControlsModel.cpp \
	$(if $(filter y,$(HAVE_HTTP)),$(SRC)/Weather/MapOverlay/SkySightControlsModel.cpp) \
	$(if $(filter y,$(HAVE_HTTP)),$(SRC)/Weather/SkySight/FieldControls.cpp) \
	$(SRC)/Weather/BackgroundDownloadProgress.cpp \
	\
	$(SRC)/Blackboard/BlackboardListener.cpp \
	$(SRC)/Blackboard/ProxyBlackboardListener.cpp \
	$(SRC)/Blackboard/RateLimitedBlackboardListener.cpp \
	$(SRC)/Blackboard/LiveBlackboard.cpp \
	$(SRC)/Blackboard/InterfaceBlackboard.cpp \
	$(SRC)/Blackboard/BlackboardListenerRegistration.cpp \
	$(SRC)/Blackboard/ScopeGPSListener.cpp \
	$(SRC)/Blackboard/ScopeCalculatedListener.cpp \
	\
	$(SRC)/Blackboard/DeviceBlackboard.cpp \
	$(SRC)/Dialogs/DialogSettings.cpp \
	$(SRC)/UIReceiveBlackboard.cpp \
	$(SRC)/FlarmProgressOverlay.cpp \
	$(SRC)/UIGlobals.cpp \
	$(SRC)/UIState.cpp \
	$(SRC)/UISettings.cpp \
	$(SRC)/DisplaySettings.cpp \
	$(SRC)/MapSettings.cpp \
	$(SRC)/SystemSettings.cpp \
	$(SRC)/Audio/Settings.cpp \
	$(SRC)/Audio/VarioSettings.cpp \
	$(SRC)/MergeThread.cpp \
	$(SRC)/CalculationThread.cpp \
	$(SRC)/DisplayMode.cpp \
	\
	$(SRC)/Markers/Markers.cpp \
	$(SRC)/Session/SessionFile.cpp \
	\
	$(SRC)/FlightStatistics.cpp \
	$(SRC)/FlightInfo.cpp \
	$(SRC)/Renderer/FlightStatisticsRenderer.cpp \
	$(SRC)/Renderer/BarographRenderer.cpp \
	$(SRC)/Renderer/ClimbChartRenderer.cpp \
	$(SRC)/Renderer/GlidePolarRenderer.cpp \
	$(SRC)/Renderer/GlidePolarInfoRenderer.cpp \
	$(SRC)/Renderer/WindChartRenderer.cpp \
	$(SRC)/Renderer/CuRenderer.cpp \
	$(SRC)/Renderer/MacCreadyRenderer.cpp \
	$(SRC)/Renderer/VarioHistogramRenderer.cpp \
	$(SRC)/Renderer/TaskLegRenderer.cpp \
	$(SRC)/Renderer/TaskSpeedRenderer.cpp \
	$(SRC)/Renderer/MapScaleRenderer.cpp \
	$(SRC)/Renderer/DistanceRingsRenderer.cpp \
	\
	$(SRC)/Simulator.cpp \
	$(SRC)/Asset.cpp \
	$(SRC)/Hardware/CPU.cpp \
	$(SRC)/Hardware/RotateDisplay.cpp \
	$(SRC)/Hardware/DisplayDPI.cpp \
	$(SRC)/Hardware/DisplayGlue.cpp \
	$(SRC)/Hardware/SystemPower.cpp \
	$(SRC)/Hardware/Vibrator.cpp \
	$(SRC)/Language/MOFile.cpp \
	$(SRC)/Language/Language.cpp \
	$(SRC)/Language/LanguageGlue.cpp \
	$(SRC)/Language/Table.cpp \
	$(SRC)/DataFilePath.cpp \
	$(SRC)/LocalPath.cpp \
	$(SRC)/UIActions.cpp \
	$(SRC)/Interface.cpp \
	$(SRC)/ActionInterface.cpp \
	$(SRC)/ProgressWindow.cpp \
	$(SRC)/ProgressGlue.cpp \
	$(SRC)/Units/Units.cpp \
	$(SRC)/Units/UnitsGlue.cpp \
	$(SRC)/Units/UnitsStore.cpp \
	$(SRC)/Formatter/Units.cpp \
	$(SRC)/Formatter/UserUnits.cpp \
	$(SRC)/Formatter/HexColor.cpp \
	$(SRC)/Formatter/GlideRatioFormatter.cpp \
	$(SRC)/Formatter/GeoPointFormatter.cpp \
	$(SRC)/Formatter/ByteSizeFormatter.cpp \
	$(SRC)/Formatter/UserGeoPointFormatter.cpp \
	$(SRC)/Formatter/TimeFormatter.cpp \
	$(SRC)/Formatter/LocalTimeFormatter.cpp \
	$(SRC)/Formatter/IGCFilenameFormatter.cpp \
	$(SRC)/Formatter/NMEAFormatter.cpp \
	$(SRC)/Formatter/AirspaceFormatter.cpp \
	$(SRC)/Formatter/AirspaceUserUnitsFormatter.cpp \
	$(SRC)/Units/Settings.cpp \
	$(SRC)/Units/Temperature.cpp \
	$(SRC)/Formatter/AngleFormatter.cpp \
	$(SRC)/FLARM/Details.cpp \
	$(SRC)/FLARM/NameDatabase.cpp \
	$(SRC)/FLARM/NameFile.cpp \
	$(SRC)/FLARM/TrafficDatabases.cpp \
	$(SRC)/FLARM/MessagingDatabase.cpp \
	$(SRC)/FLARM/MessagingFile.cpp \
	$(SRC)/UtilsSettings.cpp \
	$(SRC)/UtilsSystem.cpp \
	$(SRC)/Version.cpp \
	$(SRC)/system/StandardVersion.cpp \
	$(SRC)/Audio/Sound.cpp \
	$(SRC)/Audio/SpokenVerticalSpeed.cpp \
	$(SRC)/Compatibility/fmode.c \
	$(SRC)/Profile/Profile.cpp \
	$(SRC)/Profile/Screen.cpp \
	$(SRC)/Profile/TrackingProfile.cpp \
	$(SRC)/Profile/WeatherProfile.cpp \
	$(SRC)/Profile/SystemProfile.cpp \
	$(SRC)/Profile/ComputerProfile.cpp \
	$(SRC)/Profile/RouteProfile.cpp \
	$(SRC)/Profile/ContestProfile.cpp \
	$(SRC)/Profile/TaskProfile.cpp \
	$(SRC)/Profile/ContestProfile.cpp \
	$(SRC)/Profile/MapProfile.cpp \
	$(SRC)/Profile/PageProfile.cpp \
	$(SRC)/Profile/UIProfile.cpp \
	$(SRC)/Profile/Settings.cpp \
	$(SRC)/Profile/UnitsConfig.cpp \
	$(SRC)/Profile/DeviceConfig.cpp \
	$(SRC)/Profile/InfoBoxConfig.cpp \
	$(SRC)/Profile/AirspaceConfig.cpp \
	$(if $(filter y,$(HAVE_HTTP)),$(SRC)/Profile/NotamConfig.cpp) \
	$(SRC)/Profile/TerrainConfig.cpp \
	$(SRC)/Profile/FlarmProfile.cpp \
	\
	$(SRC)/Repository/CountryName.cpp \
	$(SRC)/Repository/FileRepository.cpp \
	$(SRC)/Repository/FileType.cpp \
	$(SRC)/Repository/Parser.cpp \
	\
	$(SRC)/Storage/PlatformStorageMonitor.cpp \
	$(SRC)/Storage/PlatformStorageHotplugMonitor.cpp \
	$(SRC)/Storage/StorageManager.cpp \
	$(SRC)/Storage/StorageEvents.cpp \
	$(SRC)/Storage/DirEntry.cpp \
	$(SRC)/Storage/StorageDevice.cpp \
	$(SRC)/Storage/StorageUtil.cpp \
	\
	$(SRC)/Job/Thread.cpp \
	$(SRC)/Job/Async.cpp \
	\
	$(SRC)/RateLimiter.cpp \
	\
	$(SRC)/Math/Screen.cpp \
	$(SRC)/Math/SunEphemeris.cpp \
	\
	$(SRC)/Screen/Layout.cpp \
	$(SRC)/ui/control/TerminalWindow.cpp \
	\
	$(SRC)/Look/GlobalFonts.cpp \
	$(SRC)/Look/DefaultFonts.cpp \
	\
	$(SRC)/Polar/PolarGlue.cpp \
	$(SRC)/Polar/PolarFileGlue.cpp \
	$(SRC)/Polar/Shape.cpp \
	$(SRC)/Polar/Polar.cpp \
	$(SRC)/Polar/Parser.cpp \
	$(SRC)/Polar/PolarStore.cpp \
	\
	$(SRC)/Protection.cpp \
	$(SRC)/BatteryTimer.cpp \
	$(SRC)/ProcessTimer.cpp \
	$(SRC)/ApplyExternalSettings.cpp \
	$(SRC)/ApplyVegaSwitches.cpp \
	$(SRC)/MainWindow.cpp \
	$(SRC)/DeviceFile.cpp \
	$(SRC)/Startup.cpp \
	$(SRC)/Components.cpp \
	$(SRC)/BackendComponents.cpp \
	$(SRC)/DataComponents.cpp \
	$(SRC)/DataGlobals.cpp \
	\
	$(SRC)/Device/Factory.cpp \
	$(SRC)/Device/Declaration.cpp \
	$(SRC)/Device/MultipleDevices.cpp \
	$(SRC)/Device/device.cpp \
	$(SRC)/Device/Port/ConfiguredPort.cpp \
	$(SRC)/Device/DataEditor.cpp \
	$(SRC)/Device/Descriptor.cpp \
	$(SRC)/Device/Dispatcher.cpp \
	$(SRC)/Device/Parser.cpp \
	$(SRC)/Device/Simulator.cpp \
	$(SRC)/Device/Util/LineSplitter.cpp \
	$(SRC)/Device/Util/NMEAWriter.cpp \
	$(SRC)/Device/Util/NMEAReader.cpp \
	$(SRC)/Device/Config.cpp \
	$(DIALOG_SOURCES) \
	\
	$(SRC)/Monitor/WindMonitor.cpp \
	$(SRC)/Monitor/AirspaceWarningMonitor.cpp \
	$(SRC)/Monitor/CurrentAirspacesWidget.cpp \
	$(SRC)/Monitor/TaskConstraintsMonitor.cpp \
	$(SRC)/Monitor/TaskAdvanceMonitor.cpp \
	$(SRC)/Monitor/MatTaskMonitor.cpp \
	$(SRC)/Monitor/TrafficMonitor.cpp \
	$(SRC)/Monitor/ClimbRateMonitor.cpp \
	$(SRC)/Monitor/AllMonitors.cpp \
	\
	$(SRC)/Hardware/PowerGlobal.cpp \
	$(SRC)/Hardware/Battery.cpp \
	$(SRC)/Hardware/DisplayBrightness.cpp \
	\
	$(SRC)/Task/ReceiveTask.cpp \

ifneq ($(TARGET),ANDROID)
ifeq ($(TARGET_IS_LINUX),y)
	XCSOAR_SOURCES += \
		$(SRC)/Storage/linux/LinuxStorageDevice.cpp \
		$(SRC)/Storage/linux/LinuxStorageMonitor.cpp \
		$(SRC)/Storage/linux/LinuxStorageHotplugMonitor.cpp
endif
endif

ifeq ($(HAVE_WIN32),y)
	XCSOAR_SOURCES += \
		$(SRC)/Storage/win/WindowsStorageDevice.cpp \
		$(SRC)/Storage/win/WindowsStorageMonitor.cpp \
		$(SRC)/Storage/win/WindowsStorageHotplugMonitor.cpp \
		$(SRC)/Storage/win/WinHotplugForward.cpp
endif

$(call SRC_TO_OBJ,$(SRC)/Dialogs/Inflate.cpp): CPPFLAGS += $(ZLIB_CPPFLAGS)
$(call SRC_TO_OBJ,$(SRC)/Weather/OPERA/Radar.cpp): CPPFLAGS += $(ZLIB_CPPFLAGS)

ifeq ($(OPENGL),y)
ifeq ($(HAVE_HTTP),y)
XCSOAR_SOURCES += \
	$(SRC)/Dialogs/Weather/MapOverlayWidget.cpp \
	$(SRC)/Dialogs/Weather/WeGlideDialog.cpp \
	$(SRC)/Dialogs/Weather/EdlSettingsWidget.cpp \
	$(SRC)/Weather/OPERA/Radar.cpp \
	$(SRC)/Weather/OPERA/RadarData.cpp \
	$(SRC)/Weather/OPERA/RadarPageOverlay.cpp \
	$(SRC)/Weather/EUMETView/Satellite.cpp \
	$(SRC)/Weather/EUMETView/SatelliteData.cpp \
	$(SRC)/Weather/EUMETView/Enhance.cpp \
	$(SRC)/Weather/EUMETView/SatellitePageOverlay.cpp \
	$(SRC)/Weather/WeGlide/PageOverlay.cpp \
	$(SRC)/Weather/MapOverlay/WeGlideControlsModel.cpp
endif
endif

ifeq ($(HAVE_HTTP),y)
XCSOAR_SOURCES += \
	$(SRC)/Weather/SkySight/ContourOverlay.cpp \
	$(SRC)/Weather/SkySight/ContourRaster.cpp \
	$(SRC)/Weather/SkySight/FieldImage.cpp \
	$(SRC)/Weather/SkySight/SkySightFileDecoder.cpp \
	$(SRC)/Weather/SkySight/SkySightClient.cpp \
	$(SRC)/Weather/SkySight/SkySightCache.cpp \
	$(SRC)/Weather/SkySight/SkySightAPI.cpp \
	$(SRC)/Weather/SkySight/SkySightRequest.cpp

$(call SRC_TO_OBJ,$(SRC)/Weather/SkySight/SkySightFileDecoder.cpp): CPPFLAGS += $(NETCDF_CPPFLAGS)
endif

ifeq ($(TARGET_IS_DARWIN),y)
XCSOAR_SOURCES += \
	$(SRC)/Apple/Services.cpp \
	$(SRC)/Apple/BackgroundSave.cpp \
	$(SRC)/Apple/DarkMode.cpp \
	$(SRC)/Apple/SoundUtil.cpp \
	$(SRC)/Apple/PathProvider.cpp \
	$(SRC)/Apple/InternalSensors.cpp \
	$(SRC)/Apple/KeyboardDetection.cpp \
	$(SRC)/Apple/Vibrator.cpp \
	$(SRC)/Apple/Share.cpp \
	$(SRC)/Apple/QRScanner.cpp \
	$(SRC)/Device/SmartDeviceSensors.cpp
endif

ifeq ($(TARGET_IS_OSX),y)
XCSOAR_SOURCES += $(SRC)/Apple/MacOSMainMenu.cpp
endif

ifeq ($(TARGET),ANDROID)
XCSOAR_SOURCES += \
	$(SRC)/java/Global.cxx \
	$(SRC)/java/Object.cxx \
	$(SRC)/java/String.cxx \
	$(SRC)/java/Exception.cxx \
	$(SRC)/java/File.cxx \
	$(SRC)/java/Path.cxx \
	$(SRC)/java/InputStream.cxx \
	$(SRC)/java/URL.cxx \
	$(SRC)/java/Closeable.cxx \
	$(SRC)/Device/SmartDeviceSensors.cpp \
	$(SRC)/Device/AndroidSensors.cpp \
	$(SRC)/Device/Port/AndroidPort.cpp \
	$(SRC)/Device/Port/AndroidBluetoothPort.cpp \
	$(SRC)/Device/Port/AndroidIOIOUartPort.cpp \
	$(SRC)/Device/Port/AndroidUsbSerialPort.cpp \
	$(SRC)/Android/NativeView.cpp \
	$(SRC)/Android/Environment.cpp \
	$(SRC)/Android/Bitmap.cpp \
	$(SRC)/Android/Product.cpp \
	$(SRC)/Android/InternalSensors.cpp \
	$(SRC)/Android/Permissions.cpp \
	$(SRC)/Android/SoundUtil.cpp \
	$(SRC)/Android/TextUtil.cpp \
	$(SRC)/Android/EventBridge.cpp \
	$(SRC)/Android/NativePortListener.cpp \
	$(SRC)/Android/NativeInputListener.cpp \
	$(SRC)/Android/PortBridge.cpp \
	$(SRC)/Android/Sensor.cpp \
	$(SRC)/Android/BluetoothHelper.cpp \
	$(SRC)/Android/NativeDetectDeviceListener.cpp \
	$(SRC)/Android/NativeSensorListener.cpp \
	$(SRC)/Android/Battery.cpp \
	$(SRC)/Android/GliderLink.cpp \
	$(SRC)/Android/Vibrator.cpp \
	$(SRC)/Android/Context.cpp \
	$(SRC)/Android/CertificateUtil.cpp \
	$(SRC)/Android/BMP085Device.cpp \
	$(SRC)/Android/I2CbaroDevice.cpp \
	$(SRC)/Android/NunchuckDevice.cpp \
	$(SRC)/Android/VoltageDevice.cpp \
	$(SRC)/Android/IOIOHelper.cpp \
	$(SRC)/Android/UsbSerialHelper.cpp \
	$(SRC)/Android/TextEntryDialog.cpp \
	$(SRC)/Android/FileProvider.cpp \
	$(SRC)/Android/QRScanner.cpp \
	$(SRC)/Android/SAFHelper.cpp \
	$(SRC)/Storage/android/SAFReader.cpp \
	$(SRC)/Storage/android/SAFOutputStream.cpp \
	$(SRC)/Storage/android/AndroidSAFStorageDevice.cpp \
	$(SRC)/Android/StorageHotplugBridge.cpp \
	$(SRC)/Storage/android/AndroidStorageMonitor.cpp \
	$(SRC)/Storage/android/AndroidStorageHotplugMonitor.cpp \
	$(SRC)/Android/Main.cpp

else
XCSOAR_SOURCES += \
	$(SRC)/CommandLine.cpp \
	$(SRC)/XCSoar.cpp

# No camera here.  Apple links Apple/QRScanner.cpp instead (the iOS
# scanner, or a stub on macOS); a new port does the same with its own
# file (see Task/QRScanner.hpp).
ifneq ($(TARGET_IS_DARWIN),y)
XCSOAR_SOURCES += $(SRC)/Task/QRScanner.cpp
endif
endif

ifeq ($(HAVE_HTTP),y)
# The builds which xcsoar.org publishes; store builds (iOS) are updated
# by their store.  Android checks at runtime that it is the APK from
# xcsoar.org, not the Play or the F-Droid build: CI packages the Play
# build from the same native code.
ifneq ($(filter UNIX KOBO WIN32OPENGL WIN64OPENGL MACOS ANDROID,\
                $(TARGET_FLAVOR)),)
XCSOAR_CPPFLAGS += -DHAVE_UPDATE_CHECK -DUPDATE_TARGET=\"$(TARGET_FLAVOR)\"
XCSOAR_SOURCES += \
	$(SRC)/Dialogs/SoftwareUpdate.cpp \
	$(SRC)/Dialogs/Settings/Panels/UpdateConfigPanel.cpp

ifeq ($(TARGET_FLAVOR),ANDROID)
XCSOAR_SOURCES += $(SRC)/Android/ApkInstaller.cpp
endif

# the builds which install a release; one installer each, see
# src/Dialogs/SoftwareInstall.hpp
ifeq ($(TARGET_FLAVOR),UNIX)
HAVE_APPIMAGE_INSTALL = y
XCSOAR_CPPFLAGS += -DHAVE_SOFTWARE_INSTALL -DHAVE_STORAGE_SOFTWARE_INSTALL
XCSOAR_SOURCES += \
	$(SRC)/Dialogs/SoftwareInstall/AppImage.cpp \
	$(SRC)/Update/AppImage/AppImage.cpp \
	$(SRC)/Update/AppImage/Signature.cpp \
	$(SRC)/Update/Version.cpp
endif

ifeq ($(TARGET_FLAVOR),KOBO)
XCSOAR_CPPFLAGS += -DHAVE_SOFTWARE_INSTALL
# the Ed25519 public key which signs official packages, in hex (see
# doc/release.rst); without it, only user repositories can update
ifneq ($(KOBO_SIGNING_KEY),)
KOBO_SIGNING_KEY_BYTES = \
	$(shell echo '$(KOBO_SIGNING_KEY)' | sed 's/../std::byte{0x&},/g')
XCSOAR_CPPFLAGS += -DXCSOAR_KOBO_SIGNING_KEY="$(KOBO_SIGNING_KEY_BYTES)"
endif
XCSOAR_SOURCES += \
	$(SRC)/Dialogs/SoftwareInstall/Kobo.cpp \
	$(SRC)/Update/Kobo/Package.cpp \
	$(SRC)/Update/Kobo/RamDisk.cpp \
	$(SRC)/Update/Version.cpp

# Rebuild Kobo.cpp when KOBO_SIGNING_KEY changes; make does not track
# preprocessor flag changes, and a stale key would refuse every
# official package
KOBO_SIGNING_KEY_STAMP = $(ABI_OUTPUT_DIR)/.kobo_signing_key.stamp
$(KOBO_SIGNING_KEY_STAMP): FORCE | $(ABI_OUTPUT_DIR)/dirstamp
	@value=$(KOBO_SIGNING_KEY); \
	if [ ! -f $@ ] || [ "$$(cat $@ 2>/dev/null)" != "$$value" ]; then \
		echo "$$value" > $@.$(RANDOM_NUMBER).tmp && \
			mv $@.$(RANDOM_NUMBER).tmp $@; \
	fi
$(call SRC_TO_OBJ,$(SRC)/Dialogs/SoftwareInstall/Kobo.cpp): \
	$(KOBO_SIGNING_KEY_STAMP)
endif

ifeq ($(TARGET_FLAVOR),ANDROID)
XCSOAR_CPPFLAGS += -DHAVE_SOFTWARE_INSTALL -DHAVE_STORAGE_SOFTWARE_INSTALL
XCSOAR_SOURCES += \
	$(SRC)/Dialogs/SoftwareInstall/Android.cpp \
	$(SRC)/Update/ApkFileName.cpp
endif
endif

XCSOAR_SOURCES += \
	$(SRC)/net/client/WeGlide/Account.cpp \
	$(SRC)/Weather/WeGlide/DeclaredStartup.cpp \
	$(SRC)/Dialogs/DownloadFileModal.cpp \
	$(SRC)/Dialogs/DownloadFilePicker.cpp \
	$(SRC)/Dialogs/DownloadFilter.cpp \
	$(SRC)/Repository/Glue.cpp \
	$(SRC)/Renderer/NOAAListRenderer.cpp \
	$(SRC)/Weather/MOSMIX/Station.cpp \
	$(SRC)/Weather/MOSMIX/Forecast.cpp \
	$(SRC)/Weather/MOSMIX/Download.cpp \
	$(SRC)/Weather/MOSMIX/AutoUpdate.cpp \
	$(SRC)/Weather/PCMet/Images.cpp \
	$(SRC)/Weather/PCMet/Georeference.cpp \
	$(SRC)/Weather/PCMet/Overlays.cpp \
	$(SRC)/Weather/NOAAGlue.cpp \
	$(SRC)/Weather/METARParser.cpp \
	$(SRC)/Weather/NOAAFormatter.cpp \
	$(SRC)/Weather/NOAADownloader.cpp \
	$(SRC)/Weather/NOAAStore.cpp \
	$(SRC)/Weather/NOAAUpdater.cpp \
	$(SRC)/Weather/xctherm/XCThermAPI.cpp \
	$(SRC)/Weather/xctherm/XCThermDownload.cpp \
	$(SRC)/Weather/xctherm/XCThermDownloadGlue.cpp \
	$(SRC)/Weather/xctherm/XCThermGeoJSON.cpp \
	$(SRC)/Weather/xctherm/XCThermGeoQuery.cpp \
	$(SRC)/Weather/xctherm/XCThermGeoJSONOverlay.cpp \
	$(SRC)/Weather/xctherm/XCThermMapOverlay.cpp \
	$(SRC)/Weather/xctherm/XCThermCatalog.cpp \
	$(SRC)/Weather/xctherm/XCThermForecastTime.cpp \
	$(SRC)/Weather/xctherm/FieldControls.cpp \
	$(SRC)/Weather/xctherm/XCThermControlsModel.cpp \
	$(SRC)/Weather/xctherm/XCThermAutoSwitch.cpp \

XCSOAR_SOURCES += \
	$(SRC)/Dialogs/Settings/Panels/SkyLinesConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/LiveTrack24ConfigPanel.cpp \
	$(SRC)/Dialogs/Settings/Panels/TrackingIntervalChoices.cpp \
	$(SRC)/Dialogs/Settings/Panels/CloudConfigPanel.cpp

XCSOAR_SOURCES += \
	$(SRC)/Tracking/LiveTrack24/SessionID.cpp \
	$(SRC)/Tracking/LiveTrack24/AppKey.cpp \
	$(SRC)/Tracking/LiveTrack24/Protocol.cpp \
	$(SRC)/Tracking/LiveTrack24/Glue.cpp \
	$(SRC)/Tracking/LiveTrack24/Client.cpp

XCSOAR_SOURCES += \
	$(SRC)/net/client/tim/Glue.cpp \
	$(SRC)/Tracking/SkyLines/Client.cpp \
	$(SRC)/Tracking/SkyLines/Assemble.cpp \
	$(SRC)/Tracking/SkyLines/Key.cpp \
	$(SRC)/Tracking/SkyLines/Glue.cpp \
	$(SRC)/Tracking/SkyLines/FlarmTrafficBuilder.cpp \
	$(SRC)/Tracking/TrackingGlue.cpp \
	$(SRC)/NetComponents.cpp

ifeq ($(OPENGL),y)
XCSOAR_SOURCES += \
	$(SRC)/Weather/EDL/Levels.cpp \
	$(SRC)/Weather/EDL/TileStore.cpp \
	$(SRC)/Weather/EDL/TileValue.cpp \
	$(SRC)/Weather/EDL/EdlMbTilesOverlay.cpp \
	$(SRC)/Weather/EDL/StateController.cpp \
	$(SRC)/Weather/EDL/FieldControls.cpp \
	$(SRC)/Weather/MapOverlay/EdlControlsModel.cpp \
	$(SRC)/Weather/EDL/Glue.cpp \
	$(SRC)/Weather/EDL/DownloadGlue.cpp
endif
else
XCSOAR_SOURCES += \
	$(SRC)/NetComponentsStub.cpp
endif

ifeq ($(HAVE_PCM_PLAYER),y)
XCSOAR_SOURCES += $(SRC)/Audio/VarioGlue.cpp
endif

# Installed system tools and selected systemd unit controls for Linux.
ifeq ($(TARGET_IS_LINUX)$(TARGET_IS_KOBO)$(TARGET_IS_ANDROID),ynn)
XCSOAR_SOURCES += \
	$(SRC)/Dialogs/Settings/Panels/SystemdConfigPanel.cpp \
	$(SRC)/Linux/SystemdServiceList.cpp

ifeq ($(USE_POLL_EVENT),y)
SYSTEM_TOOLS_DIRECTORY ?= /usr/libexec/xcsoar/system-tools
LOCAL_SYSTEM_TOOLS_DIRECTORY ?= /usr/local/libexec/xcsoar/system-tools
XCSOAR_CPPFLAGS += \
	-DSYSTEM_TOOLS_DIRECTORY=\"$(SYSTEM_TOOLS_DIRECTORY)\" \
	-DLOCAL_SYSTEM_TOOLS_DIRECTORY=\"$(LOCAL_SYSTEM_TOOLS_DIRECTORY)\"
XCSOAR_SOURCES += \
	$(SRC)/Dialogs/ProcessDialog.cpp \
	$(SRC)/Dialogs/Settings/Panels/SystemToolsPanel.cpp \
	$(SRC)/SystemTools.cpp
endif
endif

include $(topdir)/build/net-wifi.mk

XCSOAR_DEPENDS = \
	FMT \
	DBUS \
	LIBMAPWINDOW \
	LIBINFOBOX \
	FLARM \
	GETTEXT PROFILE \
	TERRAIN \
	TOPO \
	WIDGET FORM DATA_FIELD \
	LOOK \
	AUDIO SCREEN EVENT \
	RESOURCE DATA \
	DRIVER PORT \
	LIBCOMPUTER \
	LIBNMEA \
	CO IO ASYNC \
	WAYPOINTFILE \
	TASKFILE CONTEST ROUTE GLIDE \
	WAYPOINT AIRSPACE \
	LUA \
	ZZIP \
	OPERATION \
	JSON \
	LIBNET TIME OS THREAD \
	UTIL GEO MATH

ifeq ($(HAVE_HTTP),y)
XCSOAR_DEPENDS += \
	LIBHTTP \
	LIBCLIENT \
	LIBNOTAM

ifeq ($(OPENGL),y)
XCSOAR_DEPENDS += SQLITE
endif
endif

ifeq ($(HAVE_APPIMAGE_INSTALL),y)
XCSOAR_DEPENDS += LIBCRYPTO
endif

ifeq ($(TARGET_IS_DARWIN),y)
XCSOAR_LDLIBS += -framework CoreLocation -lSDL2main # include SDL2main for main() on MacOS and iOS (otherwise linking fails)
endif

ifeq ($(HAVE_HTTP),y)
XCSOAR_LDLIBS += $(NETCDF_LDLIBS)
endif

ifeq ($(ZXING),y)
XCSOAR_SOURCES += \
	$(SRC)/QR/QRCode.cpp \
	$(SRC)/Renderer/QRCodeRenderer.cpp \
	$(SRC)/Dialogs/Task/TaskQRCodeDialog.cpp

$(call SRC_TO_OBJ,$(SRC)/QR/QRCode.cpp): CPPFLAGS += $(ZXING_CPPFLAGS)
XCSOAR_LDLIBS += $(ZXING_LDLIBS)
endif

XCSOAR_STRIP = y

ifeq ($(TARGET),ANDROID)
$(eval $(call link-shared-library,$(PROGRAM_NAME),XCSOAR))
else
$(eval $(call link-program,$(PROGRAM_NAME),XCSOAR))
endif
