# Compatibility include. The canonical architecture/path table is linux-config.mk.
ifeq ($(.DEFAULT_GOAL),)
  .DEFAULT_GOAL := print-libretro-config
endif
include $(dir $(lastword $(MAKEFILE_LIST)))linux-config.mk
LIBRETRO_ARCH := $(LINUX_ARCH)
LIBRETRO_OUT := $(LINUX_OUT)
