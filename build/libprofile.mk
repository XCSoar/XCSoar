# Build rules for the profile library

PROFILE_SOURCES = \
	$(SRC)/DataFilePath.cpp \
	$(SRC)/Profile/File.cpp \
	$(SRC)/Profile/Current.cpp \
	$(SRC)/Profile/KeyStore.cpp \
	$(SRC)/Profile/Map.cpp \
	$(SRC)/Profile/StringValue.cpp \
	$(SRC)/Profile/NumericValue.cpp \
	$(SRC)/Profile/PathValue.cpp \
	$(SRC)/Profile/GeoValue.cpp \
	$(SRC)/Profile/ProfileMap.cpp \
	$(SRC)/Repository/FileType.cpp

PROFILE_DEPENDS = FMT

# Profile::Load() and Profile::Save() also read and write the device
# file and the session file
PROFILE_STORES_SOURCES = \
	$(SRC)/Profile/Profile.cpp \
	$(SRC)/DeviceFile.cpp \
	$(SRC)/Session/SessionFile.cpp

$(eval $(call link-library,profile,PROFILE))
