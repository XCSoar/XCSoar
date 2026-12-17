ifeq ($(HAVE_HTTP),y)
# Build rules for libclient, a library containing clients for various
# network services.

LIBCLIENT_SOURCES = \
	$(SRC)/net/client/auth/DeviceFlow.cpp \
	$(SRC)/net/client/auth/StoredToken.cpp \
	$(SRC)/net/client/SoaringScoring/Parse.cpp \
	$(SRC)/net/client/SoaringScoring/Client.cpp \
	$(SRC)/net/client/auth/JwtBearerSession.cpp \
	$(SRC)/net/client/FlarmHub/Client.cpp \
	$(SRC)/net/client/SyncHttp.cpp \
	$(SRC)/net/client/tim/Client.cpp \
	$(SRC)/net/client/xctherm/Http.cpp \
	$(SRC)/net/client/WeGlide/AircraftCache.cpp \
	$(SRC)/net/client/WeGlide/AircraftList.cpp \
	$(SRC)/net/client/WeGlide/Error.cpp \
	$(SRC)/net/client/WeGlide/FlightData.cpp \
	$(SRC)/net/client/WeGlide/Authorization.cpp \
	$(SRC)/net/client/WeGlide/DownloadTask.cpp \
	$(SRC)/net/client/WeGlide/ListTasks.cpp \
	$(SRC)/net/client/WeGlide/Tiles.cpp \
	$(SRC)/net/client/WeGlide/UploadFlight.cpp

# ASYNC must follow this library: the progress poll calls
# FineTimerEvent::Schedule, and the Windows linker does not rescan
# an archive it has already passed.
LIBCLIENT_DEPENDS = LIBHTTP FMT JSON ASYNC

$(eval $(call link-library,libclient,LIBCLIENT))
endif
