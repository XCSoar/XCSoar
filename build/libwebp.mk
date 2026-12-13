LIBWEBP ?= n

ifeq ($(LIBWEBP),y)
# only the decoder is needed
$(eval $(call pkg-config-library,LIBWEBP,libwebpdecoder))
LIBWEBP_CPPFLAGS += -DUSE_LIBWEBP
endif
