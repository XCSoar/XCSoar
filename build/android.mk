# Package Android as an App Bundle (.aab) and a universal APK derived
# from it.  Single-ABI and ANDROIDFAT builds use the same pipeline.

ifeq ($(TARGET),ANDROID)

### Toolchain paths

# Darwin default is set in targets.mk (Android Studio SDK).
ANDROID_SDK ?= $(HOME)/opt/android-sdk-linux
ANDROID_SDK_PLATFORM_DIR = $(ANDROID_SDK)/platforms/$(ANDROID_SDK_PLATFORM)

ANDROID_BUILD_TOOLS_DIR = $(ANDROID_SDK)/build-tools/36.0.0
AAPT2 = $(ANDROID_BUILD_TOOLS_DIR)/aapt2
D8 = $(ANDROID_BUILD_TOOLS_DIR)/d8
BUNDLETOOL = $(HOME)/opt/bundletool/bin/bundletool


### Generated directory structure

# For arch-independent objects
NO_ARCH_OUTPUT_DIR = $(TARGET_OUTPUT_DIR)/noarch

JAVA_CLASSFILES_DIR = $(NO_ARCH_OUTPUT_DIR)/classes

RES_DIR = $(NO_ARCH_OUTPUT_DIR)/res
DRAWABLE_DIR = $(RES_DIR)/drawable
RAW_DIR = $(RES_DIR)/raw
COMPILED_RES_DIR = $(NO_ARCH_OUTPUT_DIR)/compiled_resources
GEN_DIR = $(NO_ARCH_OUTPUT_DIR)/gen
PROTOBUF_OUT_DIR = $(NO_ARCH_OUTPUT_DIR)/proto_out

NATIVE_INCLUDE_DIR = $(TARGET_OUTPUT_DIR)/include

BUNDLE_BUILD_DIR = $(TARGET_OUTPUT_DIR)/$(XCSOAR_ABI)/build
ANDROID_BUNDLE_BASE = $(BUNDLE_BUILD_DIR)/base_module
# Embedded by bundletool build-bundle; final APKs honor it via the AAB.
BUNDLE_CONFIG = $(NO_ARCH_OUTPUT_DIR)/BundleConfig.json
ANDROID_ABI_DIR = $(ANDROID_BUNDLE_BASE)/lib/$(ANDROID_APK_LIB_ABI)

ANDROID_BIN = $(TARGET_BIN_DIR)


### Outputs

ANDROID_LIB_NAMES = xcsoar
JAVA_PACKAGE = org.xcsoar

# Use template manifest for all builds
MANIFEST_TEMPLATE = android/AndroidManifest.xml.template

# Determine package name for manifest based on build flags
# Priority: FOSS > PLAY > TESTING > default
ifeq ($(FOSS),y)
MANIFEST_PACKAGE = org.xcsoar.foss
MANIFEST_APP_LABEL = @string/app_name
else ifeq ($(PLAY),y)
MANIFEST_PACKAGE = org.xcsoar.play
MANIFEST_APP_LABEL = @string/app_name
else ifeq ($(TESTING),y)
MANIFEST_PACKAGE = org.xcsoar.testing
MANIFEST_APP_LABEL = @string/app_name_testing
else
MANIFEST_PACKAGE = org.xcsoar
MANIFEST_APP_LABEL = @string/app_name
endif

# Play does not allow installing APKs, and updates its build itself
ifeq ($(PLAY),y)
MANIFEST_INSTALL_PERMISSION =
else
MANIFEST_INSTALL_PERMISSION = <uses-permission android:name="android.permission.REQUEST_INSTALL_PACKAGES"/>
endif

# Set XCSOAR_TESTING based on package name (for red resources in testing builds)
ifeq ($(MANIFEST_PACKAGE),org.xcsoar.testing)
  TARGET_CPPFLAGS += -DXCSOAR_TESTING
endif

# Generate a processed manifest with the custom package name
MANIFEST_PROCESSED = $(NO_ARCH_OUTPUT_DIR)/AndroidManifest.xml
MANIFEST_PACKAGE_STAMP = $(NO_ARCH_OUTPUT_DIR)/.manifest_package.stamp
MANIFEST = $(MANIFEST_PROCESSED)

# what the processed manifest gets from make variables: a change
# rebuilds it
MANIFEST_STAMP_VALUE = $(MANIFEST_PACKAGE) \
	install=$(if $(MANIFEST_INSTALL_PERMISSION),y,n)

$(MANIFEST_PACKAGE_STAMP): FORCE | $(NO_ARCH_OUTPUT_DIR)/dirstamp
	@if [ ! -f $@ ] || \
	    [ "$$(cat $@ 2>/dev/null)" != "$(MANIFEST_STAMP_VALUE)" ]; then \
		echo "$(MANIFEST_STAMP_VALUE)" > $@.tmp && mv $@.tmp $@; \
	fi

$(MANIFEST_PROCESSED): $(MANIFEST_TEMPLATE) $(MANIFEST_PACKAGE_STAMP) $(topdir)/VERSION.txt | $(NO_ARCH_OUTPUT_DIR)/dirstamp
	@$(NQ)echo "  PROCESS $@"
	$(Q)sed -e 's/@PACKAGE_NAME@/$(MANIFEST_PACKAGE)/g' \
		-e 's|@APP_LABEL@|$(MANIFEST_APP_LABEL)|g' \
		-e 's|@INSTALL_PERMISSION@|$(MANIFEST_INSTALL_PERMISSION)|' \
		-e 's/android:versionCode="[0-9][0-9]*"/android:versionCode="$(ANDROID_VERSION_CODE)"/' \
		-e 's/android:versionName="[^"]*"/android:versionName="$(ANDROID_VERSION_NAME)"/' \
		$< > $@


### Sources

NATIVE_CLASSES := \
	FileProvider \
	TextEntryDialog \
	NativeView \
	QRScannerActivity \
	EventBridge \
	NativeSensorListener \
	NativeInputListener \
	BatteryReceiver \
	NativePortListener \
	NativeDetectDeviceListener

NATIVE_PREFIX = $(NATIVE_INCLUDE_DIR)/$(subst .,_,$(JAVA_PACKAGE))_
NATIVE_HEADERS = $(patsubst %,$(NATIVE_PREFIX)%.h,$(NATIVE_CLASSES))

JAVA_SOURCES := \
	$(wildcard android/src/*.java) \
	android/UsbSerial/usbserial/src/main/java/com/felhr/deviceids/CH34xIds.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/deviceids/CP210xIds.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/deviceids/CP2130Ids.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/deviceids/FTDISioIds.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/deviceids/Helpers.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/deviceids/PL2303Ids.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/deviceids/XdcVcpIds.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/AbstractWorkerThread.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/Buffer.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/CDCSerialDevice.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/CH34xSerialDevice.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/CP2102SerialDevice.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/CP2130SpiDevice.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/PL2303SerialDevice.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/FTDISerialDevice.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/SerialBuffer.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/SerialInputStream.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/SerialOutputStream.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/UsbSerialDebugger.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/UsbSerialDevice.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/UsbSerialInterface.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/UsbSpiDevice.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/usbserial/UsbSpiInterface.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/utils/HexData.java \
	android/UsbSerial/usbserial/src/main/java/com/felhr/utils/SafeUsbRequest.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/AnalogInput.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/CapSense.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/Closeable.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/DigitalInput.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/DigitalOutput.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/IcspMaster.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/IOIOConnection.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/IOIO.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/PulseInput.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/PwmOutput.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/Sequencer.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/SpiMaster.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/TwiMaster.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/Uart.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/exception/ConnectionLostException.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/exception/IncompatibilityException.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/api/exception/OutOfResourceException.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/AbstractPin.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/AbstractResource.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/AnalogInputImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/Board.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/CapSenseImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/Constants.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/DigitalInputImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/DigitalOutputImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/FixedReadBufferedInputStream.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/FlowControlledOutputStream.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/FlowControlledPacketSender.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/GenericResourceAllocator.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/IcspMasterImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/IncapImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/IncomingState.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/InterruptibleQueue.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/IOIOImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/IOIOProtocol.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/PwmImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/QueueInputStream.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/ResourceLifeCycle.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/ResourceManager.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/SequencerImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/SocketIOIOConnectionBootstrap.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/SocketIOIOConnection.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/SpecificResourceAllocator.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/SpiMasterImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/TwiMasterImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/UartImpl.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/impl/Version.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/spi/IOIOConnectionBootstrap.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/spi/IOIOConnectionFactory.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/spi/Log.java \
	android/ioio/IOIOLibCore/src/main/java/ioio/lib/spi/NoRuntimeSupportException.java \
	android/ioio/IOIOLibAndroid/src/main/java/ioio/lib/spi/LogImpl.java \
	android/ioio/IOIOLibAndroid/src/main/java/ioio/lib/util/android/ContextWrapperDependent.java \
	android/ioio/IOIOLibAndroidAccessory/src/main/java/ioio/lib/android/accessory/AccessoryConnectionBootstrap.java \
	android/ioio/IOIOLibAndroidAccessory/src/main/java/ioio/lib/android/accessory/Adapter.java \
	android/ioio/IOIOLibAndroidBluetooth/src/main/java/ioio/lib/android/bluetooth/BluetoothIOIOConnectionBootstrap.java \
	android/ioio/IOIOLibAndroidBluetooth/src/main/java/ioio/lib/android/bluetooth/BluetoothIOIOConnection.java \
	android/ioio/IOIOLibAndroidDevice/src/main/java/ioio/lib/android/device/DeviceConnectionBootstrap.java \
	android/ioio/IOIOLibAndroidDevice/src/main/java/ioio/lib/android/device/Streams.java


### Resources build

# Images
# Use red icon only for testing package (check package name, not just TESTING flag)
ifeq ($(MANIFEST_PACKAGE),org.xcsoar.testing)
ICON_SVG = $(topdir)/Data/graphics/logo_red.svg
else
ICON_SVG = $(topdir)/Data/graphics/logo.svg
endif

ICON_WHITE_SVG = $(topdir)/Data/graphics/logo_white.svg

ICON_PACKAGE_STAMP = $(RES_DIR)/.icon_package.stamp
$(ICON_PACKAGE_STAMP): FORCE | $(RES_DIR)/dirstamp
	@if [ ! -f $@ ] || [ "$$(cat $@ 2>/dev/null)" != "$(MANIFEST_PACKAGE)" ]; then \
		echo "$(MANIFEST_PACKAGE)" > $@.tmp && mv $@.tmp $@; \
	fi

$(RES_DIR)/drawable-ldpi/icon.png: $(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/drawable-ldpi/dirstamp
	$(Q)rsvg-convert --width=36 $< -o $@

$(RES_DIR)/drawable/icon.png: $(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/drawable/dirstamp
	$(Q)rsvg-convert --width=48 $< -o $@

$(RES_DIR)/drawable-hdpi/icon.png: $(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/drawable-hdpi/dirstamp
	$(Q)rsvg-convert --width=72 $< -o $@

$(RES_DIR)/drawable-xhdpi/icon.png: $(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/drawable-xhdpi/dirstamp
	$(Q)rsvg-convert --width=96 $< -o $@

$(RES_DIR)/drawable-xxhdpi/icon.png: $(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/drawable-xxhdpi/dirstamp
	$(Q)rsvg-convert --width=144 $< -o $@

$(RES_DIR)/drawable-xxxhdpi/icon.png: $(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/drawable-xxxhdpi/dirstamp
	$(Q)rsvg-convert --width=192 $< -o $@

# Same artwork as drawable/icon.png, under the manifest resource name.
# F-Droid skips adaptive-icon XML and does not follow the bitmap wrapper
# in mipmap/ic_launcher.xml. It does extract
# mipmap-<density>/ic_launcher.png. API 26+ still uses anydpi-v26.
$(RES_DIR)/mipmap-ldpi/ic_launcher.png \
$(RES_DIR)/mipmap-ldpi/ic_launcher_round.png: \
	$(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/mipmap-ldpi/dirstamp
	$(Q)rsvg-convert --width=36 $< -o $@

$(RES_DIR)/mipmap-mdpi/ic_launcher.png \
$(RES_DIR)/mipmap-mdpi/ic_launcher_round.png: \
	$(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/mipmap-mdpi/dirstamp
	$(Q)rsvg-convert --width=48 $< -o $@

$(RES_DIR)/mipmap-hdpi/ic_launcher.png \
$(RES_DIR)/mipmap-hdpi/ic_launcher_round.png: \
	$(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/mipmap-hdpi/dirstamp
	$(Q)rsvg-convert --width=72 $< -o $@

$(RES_DIR)/mipmap-xhdpi/ic_launcher.png \
$(RES_DIR)/mipmap-xhdpi/ic_launcher_round.png: \
	$(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/mipmap-xhdpi/dirstamp
	$(Q)rsvg-convert --width=96 $< -o $@

$(RES_DIR)/mipmap-xxhdpi/ic_launcher.png \
$(RES_DIR)/mipmap-xxhdpi/ic_launcher_round.png: \
	$(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/mipmap-xxhdpi/dirstamp
	$(Q)rsvg-convert --width=144 $< -o $@

$(RES_DIR)/mipmap-xxxhdpi/ic_launcher.png \
$(RES_DIR)/mipmap-xxxhdpi/ic_launcher_round.png: \
	$(ICON_SVG) $(ICON_PACKAGE_STAMP) | $(RES_DIR)/mipmap-xxxhdpi/dirstamp
	$(Q)rsvg-convert --width=192 $< -o $@

# F-Droid reads this from the source checkout after the build, not from
# the APK. Always the public logo (testing builds use a red ICON_SVG).
FASTLANE_ICON = $(topdir)/fastlane/metadata/android/en-US/images/icon.png
$(FASTLANE_ICON): $(topdir)/Data/graphics/logo.svg
	$(Q)$(MKDIR) -p $(dir $@)
	$(Q)rsvg-convert --width=512 $< -o $@

$(RES_DIR)/drawable/notification_icon.png: $(ICON_WHITE_SVG) | $(RES_DIR)/drawable/dirstamp
	$(Q)rsvg-convert --width=24 $< -o $@

$(RES_DIR)/drawable-hdpi/notification_icon.png: $(ICON_WHITE_SVG) | $(RES_DIR)/drawable-hdpi/dirstamp
	$(Q)rsvg-convert --width=36 $< -o $@

$(RES_DIR)/drawable-xhdpi/notification_icon.png: $(ICON_WHITE_SVG) | $(RES_DIR)/drawable-xhdpi/dirstamp
	$(Q)rsvg-convert --width=48 $< -o $@

$(RES_DIR)/drawable-xxhdpi/notification_icon.png: $(ICON_WHITE_SVG) | $(RES_DIR)/drawable-xxhdpi/dirstamp
	$(Q)rsvg-convert --width=72 $< -o $@

$(RES_DIR)/drawable-xxxhdpi/notification_icon.png: $(ICON_WHITE_SVG) | $(RES_DIR)/drawable-xxxhdpi/dirstamp
	$(Q)rsvg-convert --width=96 $< -o $@

PNG2 := $(patsubst $(DATA)/graphics/%.bmp,$(DRAWABLE_DIR)/%.png,$(BMP_LAUNCH_ALL))
$(PNG2): $(DRAWABLE_DIR)/%.png: $(DATA)/graphics/%.bmp | $(DRAWABLE_DIR)/dirstamp
	$(Q)$(IM_CONVERT) $< $@

# Copy splash/title PNGs directly from SVG-rendered PNGs (preserving alpha)
# instead of going through BMP (which flattens onto white background)
PNG3_SPLASH := $(patsubst $(DATA)/graphics/%.bmp,$(DRAWABLE_DIR)/%.png,$(BMP_SPLASH_320) $(BMP_SPLASH_160) $(BMP_SPLASH_80))
$(PNG3_SPLASH): $(DRAWABLE_DIR)/%.png: $(DATA)/graphics/%.png | $(DRAWABLE_DIR)/dirstamp
	$(Q)cp $< $@

PNG3_TITLE := $(patsubst $(DATA)/graphics/%.bmp,$(DRAWABLE_DIR)/%.png,$(BMP_TITLE_640) $(BMP_TITLE_320) $(BMP_TITLE_110))
$(PNG3_TITLE): $(DRAWABLE_DIR)/%.png: $(DATA)/graphics/%.png | $(DRAWABLE_DIR)/dirstamp
	$(Q)cp $< $@

PNG3 := $(PNG3_SPLASH) $(PNG3_TITLE)

PNG4 := $(patsubst $(DATA)/icons/%.bmp,$(DRAWABLE_DIR)/%.png,$(BMP_ICONS_ALL))
$(PNG4): $(DRAWABLE_DIR)/%.png: $(DATA)/icons/%.png | $(DRAWABLE_DIR)/dirstamp
	$(Q)cp $< $@

PNG5 := $(patsubst $(DATA)/graphics/%.bmp,$(DRAWABLE_DIR)/%.png,$(BMP_DIALOG_TITLE) $(BMP_PROGRESS_BORDER))
$(PNG5): $(DRAWABLE_DIR)/%.png: $(DATA)/graphics/%.bmp | $(DRAWABLE_DIR)/dirstamp
	$(Q)$(IM_CONVERT) $< $@

####### gesture icons, drawn from the name in Data/resources.txt
PNG6 := $(addprefix $(DRAWABLE_DIR)/gesture_,$(addsuffix .png,$(GESTURES)))
$(PNG6): $(DRAWABLE_DIR)/gesture_%.png: $(DATA)/graphics2/gesture_%.svg | $(DRAWABLE_DIR)/dirstamp
	$(Q)rsvg-convert --width=82 --height=82 $< -o $@

####### permission disclosure graphics from SVG sources
PNG7 := $(DRAWABLE_DIR)/location_pin.png $(DRAWABLE_DIR)/notification_bell.png $(DRAWABLE_DIR)/bluetooth.png $(DRAWABLE_DIR)/warning_triangle.png
$(PNG7): $(DRAWABLE_DIR)/%.png: Data/graphics/%.svg | $(DRAWABLE_DIR)/dirstamp
	$(Q)rsvg-convert --width=80 --height=80 $< -o $@

####### RGBA splash logos for dark mode (transparent background)
PNG8a := $(patsubst $(DATA)/graphics2/%.png,$(DRAWABLE_DIR)/%.png,$(PNG_SPLASH_320_RGBA) $(PNG_SPLASH_160_RGBA) $(PNG_SPLASH_80_RGBA))
$(PNG8a): $(DRAWABLE_DIR)/%.png: $(DATA)/graphics2/%.png | $(DRAWABLE_DIR)/dirstamp
	$(Q)cp $< $@

####### title PNGs with alpha (normal + white)
PNG8 := $(patsubst $(DATA)/graphics2/%.png,$(DRAWABLE_DIR)/%.png,$(PNG_TITLE_110_RGBA) $(PNG_TITLE_320_RGBA) $(PNG_TITLE_640_RGBA) $(PNG_TITLE_WHITE_320_RGBA) $(PNG_TITLE_WHITE_640_RGBA))
$(PNG8): $(DRAWABLE_DIR)/%.png: $(DATA)/graphics2/%.png | $(DRAWABLE_DIR)/dirstamp
	$(Q)cp $< $@

####### launcher RGBA halves (preserving alpha for dark mode)
PNG9 := $(patsubst $(DATA)/graphics2/%.png,$(DRAWABLE_DIR)/%.png,$(PNG_LAUNCH_FLY_640_RGBA) $(PNG_LAUNCH_SIM_640_RGBA))
$(PNG9): $(DRAWABLE_DIR)/%.png: $(DATA)/graphics2/%.png | $(DRAWABLE_DIR)/dirstamp
	$(Q)cp $< $@

PNG_FILES = $(PNG2) $(PNG3) $(PNG4) $(PNG5) $(PNG6) $(PNG7) $(PNG8a) $(PNG8) $(PNG9) \
	$(RES_DIR)/drawable-ldpi/icon.png \
	$(RES_DIR)/drawable/icon.png \
	$(RES_DIR)/drawable-hdpi/icon.png \
	$(RES_DIR)/drawable-xhdpi/icon.png \
	$(RES_DIR)/drawable-xxhdpi/icon.png \
	$(RES_DIR)/drawable-xxxhdpi/icon.png \
	$(RES_DIR)/mipmap-ldpi/ic_launcher.png \
	$(RES_DIR)/mipmap-ldpi/ic_launcher_round.png \
	$(RES_DIR)/mipmap-mdpi/ic_launcher.png \
	$(RES_DIR)/mipmap-mdpi/ic_launcher_round.png \
	$(RES_DIR)/mipmap-hdpi/ic_launcher.png \
	$(RES_DIR)/mipmap-hdpi/ic_launcher_round.png \
	$(RES_DIR)/mipmap-xhdpi/ic_launcher.png \
	$(RES_DIR)/mipmap-xhdpi/ic_launcher_round.png \
	$(RES_DIR)/mipmap-xxhdpi/ic_launcher.png \
	$(RES_DIR)/mipmap-xxhdpi/ic_launcher_round.png \
	$(RES_DIR)/mipmap-xxxhdpi/ic_launcher.png \
	$(RES_DIR)/mipmap-xxxhdpi/ic_launcher_round.png \
	$(RES_DIR)/drawable/notification_icon.png \
	$(RES_DIR)/drawable-hdpi/notification_icon.png \
	$(RES_DIR)/drawable-xhdpi/notification_icon.png \
	$(RES_DIR)/drawable-xxhdpi/notification_icon.png \
	$(RES_DIR)/drawable-xxxhdpi/notification_icon.png

# Sounds.  Raw .ogg must be stored uncompressed in the APK (-0 ogg on aapt2
# link) and in the App Bundle (BUNDLE_CONFIG / build-bundle --config):
# SoundPool uses openRawResourceFd, which does not work on deflated res/raw ogg.
SOUNDS = fail insert remove beep_bweep beep_clear beep_drip
SOUNDS += traffic_low traffic_important traffic_urgent above below level
SOUNDS += airspace_near airspace_above airspace_inside
SOUNDS += $(addprefix oclock_,1 2 3 4 5 6 7 8 9 10 11 12)
SOUNDS += $(addprefix number_,0 1 2 3 4 5 6 7 8 9)
SOUNDS += point minus hundred thousand
SOUNDS += $(addsuffix _end,$(addprefix number_,0 1 2 3 4 5 6 7 8 9))
SOUNDS += thousand_end
SOUND_FILES = $(patsubst %,$(RAW_DIR)/%.ogg,$(SOUNDS))

# Vorbis -q 5: nominal quality (~160 kb/s class); was 1 for smallest APK
OGGENC = oggenc --quiet --quality 5

$(SOUND_FILES): $(RAW_DIR)/%.ogg: Data/sound/%.wav | $(RAW_DIR)/dirstamp
	@$(NQ)echo "  OGGENC  $@"
	$(Q)$(OGGENC) -o $@ $<

# XMLs
ANDROID_XML_RES := $(wildcard android/res/*/*.xml)
ANDROID_XML_RES_NO_STRINGS := $(filter-out android/res/values/strings.xml android/res/xml/shortcuts.xml,$(ANDROID_XML_RES))
ANDROID_XML_RES_COPIES_NO_STRINGS := $(patsubst android/res/%,$(RES_DIR)/%,$(ANDROID_XML_RES_NO_STRINGS))
$(ANDROID_XML_RES_COPIES_NO_STRINGS): $(RES_DIR)/%: android/res/%
	$(Q)-$(MKDIR) -p $(dir $@)
	$(Q)cp $< $@

# Launcher shortcuts name the installed package, which differs for the
# FOSS and Play builds.
$(RES_DIR)/xml/shortcuts.xml: android/res/xml/shortcuts.xml $(MANIFEST_PACKAGE_STAMP)
	$(Q)-$(MKDIR) -p $(dir $@)
	$(Q)sed -e 's/@PACKAGE_NAME@/$(MANIFEST_PACKAGE)/g' $< > $@

$(RES_DIR)/values/strings.xml: android/res/values/strings.xml | $(RES_DIR)/values/dirstamp
	$(Q)-$(MKDIR) -p $(dir $@)
	$(Q)sed 's/XCSoar/$(PRODUCT_NAME)/g' $< > $@

# Convert resources to protobuf format with AAPT2 (build and unzip an apk)
$(PROTOBUF_OUT_DIR)/dirstamp: $(PNG_FILES) $(FASTLANE_ICON) $(SOUND_FILES) $(ANDROID_XML_RES_COPIES_NO_STRINGS) $(RES_DIR)/xml/shortcuts.xml $(RES_DIR)/values/strings.xml $(MANIFEST) | $(GEN_DIR)/dirstamp $(COMPILED_RES_DIR)/dirstamp
	@$(NQ)echo "  AAPT2"
	$(Q)find $(RES_DIR) -name dirstamp -type f -delete
	$(Q)$(AAPT2) compile \
		-o $(COMPILED_RES_DIR) \
		--dir $(RES_DIR)
	$(Q)rm -f $(COMPILED_RES_DIR)/*dirstamp.flat
	$(Q)$(AAPT2) link --proto-format --auto-add-overlay \
		-0 ogg \
		--custom-package $(JAVA_PACKAGE) \
		--manifest $(MANIFEST) \
		-R $(COMPILED_RES_DIR)/*.flat \
		--java $(GEN_DIR) \
		-I $(ANDROID_SDK_PLATFORM_DIR)/android.jar \
		-o $(NO_ARCH_OUTPUT_DIR)/resources.apk
	$(Q)$(UNZIP) -o $(NO_ARCH_OUTPUT_DIR)/resources.apk \
		-d $(PROTOBUF_OUT_DIR)
	$(Q)touch $@

# R.java is generated by aapt2, when base package is generated
$(GEN_DIR)/org/xcsoar/R.java: $(PROTOBUF_OUT_DIR)/dirstamp


### Java build

# Everything below lands in $(NO_ARCH_OUTPUT_DIR), which every ABI shares.
# A fat-binary build reaches it from each of its four per-ABI submakes, and
# make can serialise a target only within one make instance: with -j the
# four would run javac, zip and D8 over the same files at the same time.
# The zip recipe removes classes.zip before writing it, so a concurrent D8
# can find no input at all and the build dies on a missing file.
#
# The parent builds these once -- they are prerequisites of the rule that
# starts the submake -- and passes NO_ARCH_READY=y, which leaves the
# submake with no recipe for them and so nothing to write here.
ifneq ($(NO_ARCH_READY),y)

# Note: Requires JDK 17 or later. JAVA_HOME should point to JDK 17 installation.
$(NO_ARCH_OUTPUT_DIR)/classes.zip: $(JAVA_SOURCES) $(GEN_DIR)/org/xcsoar/R.java | $(JAVA_CLASSFILES_DIR)/dirstamp
	@$(NQ)echo "  JAVAC   $(JAVA_CLASSFILES_DIR)"
	$(Q)$(filter-out -Werror,$(JAVAC)) \
		--release 17 \
		-Xlint:all \
		-Xlint:-deprecation \
		-Xlint:-options \
		-Xlint:-serial \
		-Xlint:-static \
		-Xlint:-this-escape \
		-cp $(ANDROID_SDK_PLATFORM_DIR)/android.jar:$(JAVA_CLASSFILES_DIR) \
		-d $(JAVA_CLASSFILES_DIR) $(GEN_DIR)/org/xcsoar/R.java \
		-h $(NATIVE_INCLUDE_DIR) \
		$(JAVA_SOURCES)
	$(Q)rm -f $(NO_ARCH_OUTPUT_DIR)/classes.zip
	$(Q)$(ZIP) -0 -r $(NO_ARCH_OUTPUT_DIR)/classes.zip $(JAVA_CLASSFILES_DIR)

# Note: Using Java 17, but desugaring is still needed because Java 17
# generates invoke-dynamic for lambdas/method references which D8 must convert.
$(NO_ARCH_OUTPUT_DIR)/classes.dex: $(NO_ARCH_OUTPUT_DIR)/classes.zip
	@$(NQ)echo "  D8      $@"
	$(Q)$(D8) \
		--min-api 21 \
		--lib $(ANDROID_SDK_PLATFORM_DIR)/android.jar \
		--output $(NO_ARCH_OUTPUT_DIR) $(NO_ARCH_OUTPUT_DIR)/classes.zip

endif # !NO_ARCH_READY

# Native headers generated at Java compile step.  This rule carries no
# recipe -- javac -h writes them as a side effect above -- so it stays
# outside the guard: it is what tells a submake that an absent header is
# accounted for, and it can write nothing itself.
$(NATIVE_HEADERS): $(NO_ARCH_OUTPUT_DIR)/classes.dex


### Native libraries build

ifeq ($(FAT_BINARY),y)

# generate binaries for all ABIs
ANDROID_LIB_BUILD =
ANDROID_THIRDPARTY_STAMPS =

# Example: $(eval $(call generate-abi,xcsoar,armeabi-v7a,ANDROID7))
define generate-abi

ANDROID_LIB_BUILD += $$(ANDROID_BUNDLE_BASE)/lib/$(2)/lib$(1).so

# copy libxcsoar.so to ANDROIDFAT
$$(ANDROID_BUNDLE_BASE)/lib/$(2)/lib$(1).so: $$(TARGET_OUTPUT_DIR)/$(2)/$$(XCSOAR_ABI)/bin/lib$(1).so | $$(ANDROID_BUNDLE_BASE)/lib/$(2)/dirstamp
	$$(Q)cp $$< $$@

# build third-party libraries
ANDROID_THIRDPARTY_STAMPS += $$(TARGET_OUTPUT_DIR)/$(2)/thirdparty.stamp
$$(TARGET_OUTPUT_DIR)/$(2)/thirdparty.stamp: FORCE
	$$(Q)$$(MAKE) TARGET_OUTPUT_DIR=$$(TARGET_OUTPUT_DIR) TARGET=$(3) DEBUG=$$(DEBUG) USE_CCACHE=$$(USE_CCACHE) libs

# build libxcsoar.so
# NO_ARCH_READY=y: the noarch outputs are prerequisites above, so they are
# already built; without it all four submakes would rebuild them at once.
$$(TARGET_OUTPUT_DIR)/$(2)/$$(XCSOAR_ABI)/bin/lib$(1).so: $(NATIVE_HEADERS) generate boost FORCE
	$$(Q)$$(MAKE) TARGET_OUTPUT_DIR=$$(TARGET_OUTPUT_DIR) TARGET=$(3) DEBUG=$$(DEBUG) USE_CCACHE=$$(USE_CCACHE) NO_ARCH_READY=y $$@

# Unstripped .so (paths lib/<ABI>/) for Google Play; must retain debug info.
# Rely on lib$(1).so (submake) not lib$(1)-ns.so: fat-binary build omits -ns in
# the parent graph; the submake still leaves the unstripped sibling when the
# stripped .so is built.
ANDROID_SYMBOLICATION_BUILD += $$(BUNDLE_BUILD_DIR)/symbols/lib/$(2)/lib$(1).so
$$(BUNDLE_BUILD_DIR)/symbols/lib/$(2)/lib$(1).so: $$(TARGET_OUTPUT_DIR)/$(2)/$$(XCSOAR_ABI)/bin/lib$(1).so | $$(BUNDLE_BUILD_DIR)/symbols/lib/$(2)/dirstamp
	$$(Q)cp $$(dir $$<)lib$(1)-ns.so $$@

endef

# Example: $(eval $(call generate-abi,xcsoar))
define generate-all-abis
$(eval $(call generate-abi,$(1),armeabi-v7a,ANDROID7))
$(eval $(call generate-abi,$(1),x86,ANDROID86))
$(eval $(call generate-abi,$(1),arm64-v8a,ANDROIDAARCH64))
$(eval $(call generate-abi,$(1),x86_64,ANDROIDX64))
endef

$(foreach NAME,$(ANDROID_LIB_NAMES),$(eval $(call generate-all-abis,$(NAME))))

.PHONY: libs compile
libs: $(ANDROID_THIRDPARTY_STAMPS)
compile: $(ANDROID_LIB_BUILD)

# Generate symbols.zip (native debug symbols) for Google Play, which
# allows Google Play to symbolicate native crash stack traces.
# Zip from inside lib/ so entries are <ABI>/lib*.so (Play rejects lib/<ABI>/...).
# Only *.so: zipping "." also picked up Make dirstamps and failed Play validation.
$(TARGET_OUTPUT_DIR)/symbols.zip: $(ANDROID_SYMBOLICATION_BUILD)
	cd $(BUNDLE_BUILD_DIR)/symbols/lib && find . -name '*.so' -print | $(ZIP) -r $(abspath $@) -@

else # !FAT_BINARY

# Explicitly add dependencies on these cpp sources to generated headers
# Required to avoid race condition on 1st build, when compiler .d files are not yet available
$(call SRC_TO_OBJ,$(SRC)/Android/Main.cpp): $(NATIVE_HEADERS)
$(call SRC_TO_OBJ,$(SRC)/Android/EventBridge.cpp): $(NATIVE_HEADERS)
$(call SRC_TO_OBJ,$(SRC)/Android/NativeSensorListener.cpp): $(NATIVE_HEADERS)
$(call SRC_TO_OBJ,$(SRC)/Android/NativeDetectDeviceListener.cpp): $(NATIVE_HEADERS)
$(call SRC_TO_OBJ,$(SRC)/Android/Battery.cpp): $(NATIVE_HEADERS)
$(call SRC_TO_OBJ,$(SRC)/Android/NativePortListener.cpp): $(NATIVE_HEADERS)
$(call SRC_TO_OBJ,$(SRC)/Android/NativeInputListener.cpp): $(NATIVE_HEADERS)
$(call SRC_TO_OBJ,$(SRC)/Android/TextEntryDialog.cpp): $(NATIVE_HEADERS)
$(call SRC_TO_OBJ,$(SRC)/Android/FileProvider.cpp): $(NATIVE_HEADERS)
$(call SRC_TO_OBJ,$(SRC)/Android/QRScanner.cpp): $(NATIVE_HEADERS)

ANDROID_LIB_BUILD = $(patsubst %,$(ANDROID_ABI_DIR)/lib%.so,$(ANDROID_LIB_NAMES))
$(ANDROID_LIB_BUILD): $(ANDROID_ABI_DIR)/lib%.so: $(ABI_BIN_DIR)/lib%.so | $(ANDROID_ABI_DIR)/dirstamp
	$(Q)cp $< $@

# Native debug symbols for Google Play (single-ABI).  Staged under lib/<ABI>/.
ANDROID_NATIVE_SYMBOL_LIBS = $(foreach N,$(ANDROID_LIB_NAMES),$(BUNDLE_BUILD_DIR)/native-debug-symbols/lib/$(ANDROID_APK_LIB_ABI)/lib$(N).so)
$(BUNDLE_BUILD_DIR)/native-debug-symbols/lib/$(ANDROID_APK_LIB_ABI)/lib%.so: $(ABI_BIN_DIR)/lib%.so | $(BUNDLE_BUILD_DIR)/native-debug-symbols/lib/$(ANDROID_APK_LIB_ABI)/dirstamp
	$(Q)cp $(ABI_BIN_DIR)/lib$*-ns.so $@

$(TARGET_OUTPUT_DIR)/symbols.zip: $(ANDROID_NATIVE_SYMBOL_LIBS)
	cd $(BUNDLE_BUILD_DIR)/native-debug-symbols/lib && find . -name '*.so' -print | $(ZIP) -r $(abspath $@) -@

endif # !FAT_BINARY


### Keystores

# Generate ~/.android/debug.keystore, if it does not exists, as the official
# Android build tools do it:
DEBUG_KEYSTORE = $(HOME)/.android/debug.keystore
DEBUG_KEY_ALIAS = androiddebugkey
DEBUG_KEY_PASSWORD = android
$(DEBUG_KEYSTORE):
	@$(NQ)echo "  KEYTOOL $@"
	$(Q)-$(MKDIR) -p $(dir $@)
	$(Q)$(KEYTOOL) -genkey -noprompt \
		-keystore $@ \
		-storepass $(DEBUG_KEY_PASSWORD) \
		-alias $(DEBUG_KEY_ALIAS) \
		-keypass $(DEBUG_KEY_PASSWORD) \
		-dname "CN=Android Debug" \
		-keyalg RSA -keysize 2048 -validity 10000


# Release keystore is optional.  Forks and unsigned CI leave
# ANDROID_KEYSTORE empty or pointing at a missing default file; those
# builds sign with the generated debug keystore above.
ANDROID_KEYSTORE ?= $(HOME)/.android/mk.keystore
ANDROID_KEY_ALIAS ?= mk
# The environment variable ANDROID_KEYSTORE_PASS may be used to specify the
# keystore password; if you don't set it, you will be asked interactively
ifeq ($(origin ANDROID_KEYSTORE_PASS),environment)
JARSIGNER_RELEASE_PASSWD = -storepass:env ANDROID_KEYSTORE_PASS
# bundletool has no env: prefix; do not put the password on argv
# (make V=2 and /proc/pid/cmdline).  The APK recipe writes this file.
BUNDLE_KS_PASS_FILE = $(NO_ARCH_OUTPUT_DIR)/.ks-pass
BUNDLETOOL_RELEASE_PASSWD = --ks-pass=file:$(BUNDLE_KS_PASS_FILE)
endif

ifeq ($(ANDROID_KEYSTORE),)
  ANDROID_SIGN_KEYSTORE = $(DEBUG_KEYSTORE)
  ANDROID_SIGN_ALIAS = $(DEBUG_KEY_ALIAS)
  JARSIGNER_SIGN_PASSWD = -storepass $(DEBUG_KEY_PASSWORD)
  BUNDLETOOL_SIGN_PASSWD = --ks-pass=pass:$(DEBUG_KEY_PASSWORD)
else ifeq ($(wildcard $(ANDROID_KEYSTORE)),)
  ANDROID_SIGN_KEYSTORE = $(DEBUG_KEYSTORE)
  ANDROID_SIGN_ALIAS = $(DEBUG_KEY_ALIAS)
  JARSIGNER_SIGN_PASSWD = -storepass $(DEBUG_KEY_PASSWORD)
  BUNDLETOOL_SIGN_PASSWD = --ks-pass=pass:$(DEBUG_KEY_PASSWORD)
else
  ANDROID_SIGN_KEYSTORE = $(ANDROID_KEYSTORE)
  ANDROID_SIGN_ALIAS = $(ANDROID_KEY_ALIAS)
  JARSIGNER_SIGN_PASSWD = $(JARSIGNER_RELEASE_PASSWD)
  BUNDLETOOL_SIGN_PASSWD = $(BUNDLETOOL_RELEASE_PASSWD)
endif


### Bundle and final APK build

$(BUNDLE_CONFIG): | $(NO_ARCH_OUTPUT_DIR)/dirstamp
	@$(NQ)echo "  GEN     $@"
	$(Q)printf '%s\n' \
		'{ "compression": { "uncompressedGlob": ["**/*.ogg"] } }' > $@

$(BUNDLE_BUILD_DIR)/base.zip: $(PROTOBUF_OUT_DIR)/dirstamp $(NO_ARCH_OUTPUT_DIR)/classes.dex $(ANDROID_LIB_BUILD) | $(BUNDLE_BUILD_DIR)/dirstamp
	@$(NQ)echo "  ZIP     $(notdir $@)"
	$(Q)rm -f $@ && \
		rm -rf $(ANDROID_BUNDLE_BASE)/res \
			$(ANDROID_BUNDLE_BASE)/resources.pb \
			$(ANDROID_BUNDLE_BASE)/manifest \
			$(ANDROID_BUNDLE_BASE)/dex
	$(Q)mkdir -p $(ANDROID_BUNDLE_BASE) && \
		cp -r $(PROTOBUF_OUT_DIR)/res $(PROTOBUF_OUT_DIR)/resources.pb $(ANDROID_BUNDLE_BASE)
	$(Q)mkdir -p $(ANDROID_BUNDLE_BASE)/manifest && \
		cp $(PROTOBUF_OUT_DIR)/AndroidManifest.xml $(ANDROID_BUNDLE_BASE)/manifest/
	$(Q)mkdir -p $(ANDROID_BUNDLE_BASE)/dex && \
		cp $(NO_ARCH_OUTPUT_DIR)/classes.dex $(ANDROID_BUNDLE_BASE)/dex/
	$(Q)cd $(ANDROID_BUNDLE_BASE) && $(ZIP) -r $(abspath $@) . --exclude "*/dirstamp"

$(BUNDLE_BUILD_DIR)/unsigned.aab: $(BUNDLE_BUILD_DIR)/base.zip $(BUNDLE_CONFIG)
	@$(NQ)echo "  BUNDLE  $(notdir $@)"
	$(Q)$(BUNDLETOOL) build-bundle --overwrite --config=$(BUNDLE_CONFIG) \
		--modules $< --output $@

# Debug targets
.DELETE_ON_ERROR: $(ANDROID_BIN)/XCSoar-debug.aab
$(ANDROID_BIN)/XCSoar-debug.aab: $(BUNDLE_BUILD_DIR)/unsigned.aab $(DEBUG_KEYSTORE) | $(ANDROID_BIN)/dirstamp
	@$(NQ)echo "  SIGN    $@"
	$(Q)cp $< $@
	$(Q)$(JARSIGNER) -keystore $(DEBUG_KEYSTORE) -storepass $(DEBUG_KEY_PASSWORD) $@ $(DEBUG_KEY_ALIAS)

$(ANDROID_BIN)/XCSoar-debug.apk: $(ANDROID_BIN)/XCSoar-debug.aab $(DEBUG_KEYSTORE)
	@$(NQ)echo "  APK     $@"
	$(Q)$(BUNDLETOOL) build-apks --overwrite --mode=universal \
		--ks=$(DEBUG_KEYSTORE) --ks-pass=pass:$(DEBUG_KEY_PASSWORD) --ks-key-alias=$(DEBUG_KEY_ALIAS) \
		--bundle=$< \
		--output=$(BUNDLE_BUILD_DIR)/apkset-debug.apks
	$(Q)$(UNZIP) -p $(BUNDLE_BUILD_DIR)/apkset-debug.apks universal.apk > $@

# Release-named targets.  Always depend on a keystore: the release
# file when present, otherwise the generated debug key.
.DELETE_ON_ERROR: $(ANDROID_BIN)/XCSoar.aab
$(ANDROID_BIN)/XCSoar.aab: $(BUNDLE_BUILD_DIR)/unsigned.aab $(ANDROID_SIGN_KEYSTORE) | $(ANDROID_BIN)/dirstamp
	@$(NQ)echo "  SIGN    $@"
	$(Q)cp $< $@
	$(Q)$(JARSIGNER) -keystore $(ANDROID_SIGN_KEYSTORE) $(JARSIGNER_SIGN_PASSWD) $@ $(ANDROID_SIGN_ALIAS)

$(ANDROID_BIN)/XCSoar.apk: $(ANDROID_BIN)/XCSoar.aab
	@$(NQ)echo "  APK     $@"
	$(Q)set -e; \
	if [ -n "$(BUNDLE_KS_PASS_FILE)" ]; then \
		(umask 077; printf '%s\n' "$$ANDROID_KEYSTORE_PASS" > $(BUNDLE_KS_PASS_FILE)); \
	fi; \
	trap 'rm -f $(BUNDLE_KS_PASS_FILE)' EXIT; \
	$(BUNDLETOOL) build-apks --overwrite --mode=universal \
		--ks=$(ANDROID_SIGN_KEYSTORE) --ks-key-alias=$(ANDROID_SIGN_ALIAS) $(BUNDLETOOL_SIGN_PASSWD) \
		--bundle=$< \
		--output=$(BUNDLE_BUILD_DIR)/apkset-release.apks; \
	$(UNZIP) -p $(BUNDLE_BUILD_DIR)/apkset-release.apks universal.apk > $@; \
	chmod 644 $@

endif
