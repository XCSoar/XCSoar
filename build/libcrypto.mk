# Build rules for the crypto library

$(eval $(call pkg-config-library,LIBSODIUM,libsodium))
$(eval $(call pkg-config-library,LIBCRYPTO,libcrypto))
