# Linux phoneME stack architecture/paths. Frontends consume this table, not vice versa.
# RUNNER_ARCH names the 32-bit executable, NOT the 64-bit build host or arch=c.
ROOT ?= $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
# Deprecated input names are accepted; explicit Linux names take precedence.
ifeq ($(origin LINUX_HOST_ARCH),undefined)
  LINUX_HOST_ARCH := $(if $(filter undefined,$(origin LIBRETRO_HOST_ARCH)),$(shell uname -m),$(LIBRETRO_HOST_ARCH))
endif
RUNNER_ARCH ?= auto
# GitHub Actions reserves RUNNER_ARCH and exports X86/X64/ARM/ARM64.  Those values
# describe the hosted runner, not this project's 32-bit output selector.  Treat only the
# inherited CI spellings as auto; an unsupported command-line value remains an error.
ifeq ($(origin RUNNER_ARCH),environment)
  ifneq ($(filter X86 X64 ARM ARM64,$(RUNNER_ARCH)),)
    RUNNER_ARCH := auto
  endif
endif

ifeq ($(RUNNER_ARCH),auto)
  ifneq ($(filter x86_64 amd64 i386 i486 i586 i686,$(LINUX_HOST_ARCH)),)
    LINUX_ARCH := i386
  else ifneq ($(filter aarch64 arm64 armv7l armv8l,$(LINUX_HOST_ARCH)),)
    LINUX_ARCH := armhf
  else
    $(error Unsupported Linux host $(LINUX_HOST_ARCH); expected x86 or ARM)
  endif
else
  LINUX_ARCH := $(RUNNER_ARCH)
endif

ifeq ($(LINUX_ARCH),i386)
  RUNNER_CPU := i386
  RUNNER_CFLAGS := -m32
  CLDC_ASM_ARCH := i386
  CROSS_PREFIX ?=
else ifeq ($(LINUX_ARCH),armhf)
  RUNNER_CPU := arm
  # The CPU floor is the caller's, not this file's. Empty keeps the compiler's own default:
  # Debian/Ubuntu's arm-linux-gnueabihf is ARMv7 + VFPv3-D16 already, and the ARMv6
  # container build (#93) relies on Raspberry Pi OS's compiler defaulting to ARMv6 + VFP --
  # forcing ARMv7 here overrode that and failed its v6 check. The linux-sbc package, which
  # promises ARMv7 hard-float, passes LINUX_ARMHF_CFLAGS itself (scripts/package-release.sh).
  LINUX_ARMHF_CFLAGS ?=
  RUNNER_CFLAGS := $(LINUX_ARMHF_CFLAGS)
  # This stub is an architecture-neutral marker, also used by the armhf C VM.
  CLDC_ASM_ARCH := aarch64
  # A 32-bit Raspberry Pi is already the target ABI. Requiring Debian's cross prefix
  # there makes a clean Pi 2/Pi 4 checkout fail before compilation even though its native
  # gcc is exactly the compiler we need. ARM64 hosts still cross-compile and execute the
  # resulting armhf generators through the compatibility loader.
  ifeq ($(origin CROSS_PREFIX),undefined)
    ifneq ($(filter armv7l armv8l,$(LINUX_HOST_ARCH)),)
      CROSS_PREFIX :=
    else
      CROSS_PREFIX := arm-linux-gnueabihf-
    endif
  endif
else
  $(error RUNNER_ARCH must be auto, i386 or armhf; got $(RUNNER_ARCH))
endif

#
# Position-independent code, for building the core as a shared object.
#
# A desktop RetroArch dlopen()s its cores, so the whole stack under the core has to be
# PIC -- MIDP, CLDC and pcsl included. They are not by default because the Vita links one
# static archive and has no dlopen at all, and PIC is not free.
#
# THE OUTPUT DIRECTORY CHANGES WITH IT, deliberately. Mixing PIC and non-PIC objects in one
# archive links and then fails in ways that look like anything but the cause -- which is
# the exact failure scripts/lib/build-guard.sh exists to catch. Separate trees mean the two
# can coexist instead of wiping each other on every switch.
#
LINUX_PIC ?= 0
ifeq ($(LINUX_PIC),1)
  RUNNER_CFLAGS := $(strip $(RUNNER_CFLAGS) -fPIC)
  LINUX_OUT_SUFFIX := -pic
else
  LINUX_OUT_SUFFIX :=
endif

ifeq ($(origin LINUX_BUILD_ROOT),undefined)
  LINUX_BUILD_ROOT := $(if $(filter undefined,$(origin LIBRETRO_BUILD_ROOT)),$(abspath $(ROOT)/build/linux),$(LIBRETRO_BUILD_ROOT))
endif
# Relative overrides are repository-relative, including under 'make -C'.
LINUX_BUILD_BASE := $(if $(filter /%,$(LINUX_BUILD_ROOT)),$(LINUX_BUILD_ROOT),$(ROOT)/$(LINUX_BUILD_ROOT))
LINUX_OUT := $(abspath $(LINUX_BUILD_BASE)/$(LINUX_ARCH)$(LINUX_OUT_SUFFIX))
CLDC_CONFIG := javacall_c_linux
JAVACALL_OUTPUT_DIR := $(LINUX_OUT)/javacall
PCSL_OUTPUT_DIR := $(LINUX_OUT)/pcsl
CLDC_BUILD_DIR := $(LINUX_OUT)/cldc
CLDC_DIST_DIR := $(CLDC_BUILD_DIR)/$(CLDC_CONFIG)/dist
MIDP_OUTPUT_DIR := $(LINUX_OUT)/midp

# Tab-separated data, not shell code: the build script reads this without eval.
LINUX_CONFIG_KEYS := LINUX_ARCH RUNNER_CPU RUNNER_CFLAGS CLDC_ASM_ARCH \
    CROSS_PREFIX LINUX_OUT CLDC_CONFIG JAVACALL_OUTPUT_DIR PCSL_OUTPUT_DIR \
    CLDC_BUILD_DIR CLDC_DIST_DIR MIDP_OUTPUT_DIR
.PHONY: print-linux-config
print-linux-config:
	@$(foreach key,$(LINUX_CONFIG_KEYS),printf '%s\t%s\n' '$(key)' '$($(key))';)

# Compatibility diagnostic: preserve the old keys, but report the Linux stack paths.
.PHONY: print-libretro-config
print-libretro-config:
	@$(foreach key,$(LINUX_CONFIG_KEYS),printf '%s\t%s\n' '$(subst LINUX_OUT,LIBRETRO_OUT,$(subst LINUX_ARCH,LIBRETRO_ARCH,$(key)))' '$($(key))';)
