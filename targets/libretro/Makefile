## micromidp -- one libretro core: Linux (armhf/i386), PS Vita, or Windows (i386 DLL).
## Build the stack first with scripts/build-phoneme-linux.sh (Linux).
.DEFAULT_GOAL := all
.DELETE_ON_ERROR:
ROOT        := ../..
PHONEME     := $(ROOT)
JAVACALL    := $(ROOT)/javacall/implementation/common
platform    ?= unix
CFLAGS      ?= -O2

ifeq ($(platform),vita)
  PREFIX    ?= arm-vita-eabi-
  VITA_SRC  := vita/font_scepvf.c
  # No -DVKVM_NO_FRAMEBUFFER here. It was added believing it replaced the __vita__ test in
  # present_fb.c, but this Makefile does not compile that file -- it compiles its own
  # sources and links the javacall library built by scripts/build-phoneme-vita.sh. The
  # define sat here doing nothing while the Vita build failed on <linux/fb.h> (#77). It
  # now lives in javacall/configuration/vita/environment.gmk, which is the build that
  # reads it. No source under targets/libretro/ tests this flag.
  TARGET    := micromidp_libretro_vita.a
  OBJ_DIR   := obj/vita
  JC_OUT    := $(PHONEME)/build-javacall-vita
  PCSL_OUT  := $(PHONEME)/build-pcsl-vita/javacall_arm
  MIDP_OUT  := /tmp/build-midp-vita
  CLDC_DIST := /tmp/build-cldc-vita/javacall_vita/dist
  MIDP_CPU  := arm
  EXTRA_CFLAGS := -DVITA
else ifeq ($(platform),unix)
  include $(ROOT)/scripts/lib/linux-config.mk
  # Remember an explicitly selected toolchain even when the next 'make frontend'
  # invocation has no CROSS_PREFIX in its environment.
  ifneq ($(wildcard $(LINUX_OUT)/compiler-prefix),)
    BUILT_PREFIX := $(shell sed -n '1p' $(LINUX_OUT)/compiler-prefix)
    ifeq ($(origin CROSS_PREFIX),file)
      PREFIX ?= $(BUILT_PREFIX)
    else
      PREFIX ?= $(CROSS_PREFIX)
    endif
  else
    PREFIX ?= $(CROSS_PREFIX)
  endif
  # Only the adapter/runner belongs here. The shared stack lives in LINUX_OUT.
  LIBRETRO_BUILD_ROOT ?= $(abspath $(ROOT)/build/libretro)
  LIBRETRO_BUILD_BASE := $(if $(filter /%,$(LIBRETRO_BUILD_ROOT)),$(LIBRETRO_BUILD_ROOT),$(ROOT)/$(LIBRETRO_BUILD_ROOT))
  # PIC and non-PIC adapter objects must not overwrite each other. The stack already uses
  # the same suffix; carrying it through here also lets a release contain both the static
  # verification core and the dlopen-able RetroArch core.
  LIBRETRO_OUT := $(abspath $(LIBRETRO_BUILD_BASE)/$(LINUX_ARCH)$(LINUX_OUT_SUFFIX))
  #
  # A shared object when asked for one, because a desktop RetroArch dlopen()s its cores.
  # The static archive stays the default: the Vita needs it, and it is what the
  # verification frontend links against.
  #
  # SHARED=1 requires the stack under it to be PIC, which is LINUX_PIC=1 in
  # scripts/lib/linux-config.mk and a different output tree. Building shared against the
  # static tree links -- and then fails at load with a relocation error naming a symbol
  # rather than the cause -- so it is checked below rather than left to discover.
  #
  SHARED    ?= 0
ifeq ($(SHARED),1)
  TARGET    := $(LIBRETRO_OUT)/micromidp_libretro.so
else
  TARGET    := $(LIBRETRO_OUT)/micromidp_libretro.a
endif
  FRONTEND  := $(LIBRETRO_OUT)/test_frontend_pme
  DYNAMIC_FRONTEND := $(LIBRETRO_OUT)/test_frontend_dynamic
  OBJ_DIR   := $(LIBRETRO_OUT)/obj
  JC_OUT    := $(JAVACALL_OUTPUT_DIR)
  PCSL_OUT  := $(PCSL_OUTPUT_DIR)/javacall_$(RUNNER_CPU)
  MIDP_OUT  := $(MIDP_OUTPUT_DIR)
  CLDC_DIST := $(CLDC_DIST_DIR)
  MIDP_CPU  := $(RUNNER_CPU)
  override CFLAGS += $(RUNNER_CFLAGS)
  override LDFLAGS += $(RUNNER_CFLAGS)
else ifeq ($(platform),win)
  #
  # A DLL, because a desktop RetroArch dlopen()s its cores -- the third link form in this
  # file. The Vita folds the whole stack into one .a and the unix frontend links the
  # pieces itself; Windows needs the stack resolved at link time and sealed into the
  # shared object, which is what the --start-group below does before -shared sees it.
  #
  # MinGW rather than the MSVC that builds runMidlet.exe. Nothing links the two together:
  # RetroArch loads a core through LoadLibrary and talks to it across the C ABI, so the
  # core's toolchain is its own business. MinGW also cross-compiles from Linux, which is
  # what makes this branch testable without a Windows machine in the loop.
  #
  PREFIX    ?= i686-w64-mingw32-
  # Its own tree. build/windows/ belongs to the MSVC build, which compiles the upstream
  # phoneMEFeature/win32_x86 javacall -- a different port of a different layer, and not
  # what this core is built on top of.
  WINDOWS_OUT ?= $(abspath $(ROOT)/build/windows-mingw/i386)
  LIBRETRO_OUT := $(WINDOWS_OUT)/libretro
  TARGET    := $(LIBRETRO_OUT)/micromidp_libretro.dll
  OBJ_DIR   := $(LIBRETRO_OUT)/obj
  JC_OUT    := $(WINDOWS_OUT)/javacall
  PCSL_OUT  := $(WINDOWS_OUT)/pcsl/javacall_i386
  MIDP_OUT  := $(WINDOWS_OUT)/midp
  CLDC_DIST := $(WINDOWS_OUT)/cldc/javacall_i386_mingw/dist
  MIDP_CPU  := i386
  # No -m32: the i686 MinGW compiler is 32-bit, and it rejects the flag rather than
  # ignoring it.
else
  $(error platform must be unix, vita or win)
endif

CC := $(PREFIX)gcc
AR := $(PREFIX)ar
# ABI flags and include paths remain mandatory even with caller-supplied CFLAGS.
override CFLAGS += -std=gnu99 -Wall -Wno-unused-function $(EXTRA_CFLAGS)
#
# 44100 rather than the 22050 the boards use: retro_get_system_av_info reports this rate to
# the frontend, and the synthesiser has no resampler, so the two have to be the same number.
# libretro_core.c derives both from VKVM_AUDIO_RATE. It must divide by the 60 Hz frame rate.
#
AUDIO_RATE ?= 44100
ifneq ($(filter-out 44100 48000,$(AUDIO_RATE)),)
  $(error AUDIO_RATE must be 44100 or 48000)
endif
override CPPFLAGS += -DVKVM_AUDIO_RATE=$(AUDIO_RATE)

#
# microMIDP: the synthesiser behind vkvm_synth.h.
#   psg  jsr135_mmapi/synth.c, already inside libjavacall.a (the default)
#   mss  micro-smaf-synth from MSS_DIR, through targets/common/synth_mss.c
# Only this build changes; the phoneME stack is the same for both. See synth_mss.c for
# why the two cannot both end up in the link.
#
VKVM_SYNTH ?= psg
MSS_OBJS :=
ifeq ($(VKVM_SYNTH),mss)
  ifeq ($(filter unix win,$(platform)),)
    $(error VKVM_SYNTH=mss requires platform=unix or platform=win)
  endif
  MSS_DIR ?= $(ROOT)/third_party/micro-smaf-synth
  ifeq ($(wildcard $(MSS_DIR)/mss.mk),)
    $(error VKVM_SYNTH=mss needs MSS_DIR pointing at a micro-smaf-synth checkout (no $(MSS_DIR)/mss.mk))
  endif
  include $(MSS_DIR)/mss.mk
  # Sixteen FM voices is the engine's design point. The arena holds the patches and the
  # compiled clip, about 8 bytes per MIDI event; 256 KiB is far beyond what the media pool
  # in multimedia.c can hand over.
  VKVM_SYNTH_VOICES ?= 16
  VKVM_SYNTH_ARENA_BYTES ?= 262144
  override CPPFLAGS += -DVKVM_SYNTH_MSS=1 -DVKVM_SYNTH_VOICES=$(VKVM_SYNTH_VOICES) \
      -DVKVM_SYNTH_ARENA_BYTES=$(VKVM_SYNTH_ARENA_BYTES) -I$(MSS_INCLUDE_DIR)
  # External profiles use POSIX allocation. The Windows core uses the built-in bank.
  ifeq ($(platform),unix)
    override CPPFLAGS += -DVKVM_MSS_PROFILE_FILE=1
  endif
  HEADERS_MSS := $(MSS_INCLUDE_DIR)/mss/mss.h
  MSS_OBJS := $(OBJ_DIR)/common/synth_mss.o \
      $(patsubst %.c,$(OBJ_DIR)/mss/%.o,$(notdir $(MSS_SOURCES)))
else ifneq ($(VKVM_SYNTH),psg)
  $(error VKVM_SYNTH must be psg or mss)
endif
override CPPFLAGS += -Iinclude -I$(ROOT)/targets/common/include \
    -I$(ROOT)/javacall/implementation/jsr135_mmapi \
    -I$(JAVACALL) -I$(JC_OUT)/inc \
    -I$(PHONEME)/midp/src/ams/ams_base_cldc/include \
    -I$(PHONEME)/midp/src/ams/suitestore/common_api/include \
    -I$(PHONEME)/midp/src/core/string/include \
    -I$(PHONEME)/midp/src/core/global_status/include \
    -I$(PHONEME)/midp/src/core/storage/include \
    -I$(PHONEME)/pcsl/types -I$(PHONEME)/pcsl/string \
    -I$(PHONEME)/pcsl/string/utf16 -I$(PCSL_OUT)/inc \
    -I$(MIDP_OUT)/generated -I$(CLDC_DIST)/include

OBJS := $(OBJ_DIR)/libretro_core.o $(OBJ_DIR)/libretro_input.o $(OBJ_DIR)/keypad.o $(OBJ_DIR)/audio.o $(OBJ_DIR)/common/audio_synth.o $(OBJ_DIR)/common/vkvm_ams.o $(VITA_SRC:%.c=$(OBJ_DIR)/%.o) $(MSS_OBJS)
HEADERS := $(wildcard include/*.h src/*.h $(ROOT)/targets/common/include/*.h $(JAVACALL)/*.h) \
    $(CLDC_DIST)/include/jvmconfig.h $(HEADERS_MSS)
FLAGS_STAMP := $(OBJ_DIR)/.flags

# Make does not track compiler options. Update the stamp only when they change.
$(FLAGS_STAMP): FORCE
	@mkdir -p $(OBJ_DIR)
	@printf '%s\n' '$(CC)' '$(CFLAGS)' '$(CPPFLAGS)' '$(LDFLAGS)' > $@.tmp
	@cmp -s $@.tmp $@ && rm -f $@.tmp || mv -f $@.tmp $@

$(OBJ_DIR)/%.o: src/%.c $(FLAGS_STAMP) $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(OBJ_DIR)/vita/%.o: vita/%.c $(FLAGS_STAMP) $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(OBJ_DIR)/common/%.o: $(ROOT)/targets/common/%.c $(FLAGS_STAMP) $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

# The engine is C11 (stdatomic), and its own warnings are its own business; only the
# ABI and optimisation flags are carried over from this build.
$(OBJ_DIR)/mss/%.o: $(MSS_DIR)/src/%.c $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CC) -I$(MSS_INCLUDE_DIR) $(filter-out -std=% -W%,$(CFLAGS)) $(MSS_CFLAGS) -c -o $@ $<

# --start-group resolves the MIDP <-> VM <-> javacall circular references.
STACK_LIBS := $(MIDP_OUT)/bin/$(MIDP_CPU)/libjvm.a $(JC_OUT)/lib/libjavacall.a \
    $(addprefix $(PCSL_OUT)/lib/libpcsl_,file.a memory.a network.a print.a string.a escfilenames.a)
ifeq ($(platform),win)
#
# ws2_32 for the sockets under javacall's network layer, winmm for the clock, and
# pthread because net_posix resolves host names on a thread of its own.
#
# That last one is not VKVM_NO_THREADS territory. That flag is about the VM's own
# threading, which this build does compile out; the resolver thread is separate and
# exists precisely so getaddrinfo cannot block the VM. It is one pthread_create in
# javacall_network_gethostbyname_start, and it is needed on every platform with sockets.
#
# Linked statically, with libgcc and libstdc++, because a libretro core is a single file
# a user drops into a cores directory. A DLL that needs libwinpthread-1.dll beside it
# fails to load with a message naming the missing DLL and nothing about which core wanted
# it.
#
LIBS := -Wl,--start-group $(STACK_LIBS) -Wl,--end-group -lws2_32 -lwinmm -lpthread -lm
override LDFLAGS += -static -static-libgcc -static-libstdc++
else
LIBS := -Wl,--start-group $(STACK_LIBS) -Wl,--end-group -lpthread -lm
endif

ifeq ($(platform),win)
# One DLL carrying the whole stack, which is what RetroArch loads.
all: $(TARGET)

$(TARGET): $(OBJS) $(STACK_LIBS)
	@mkdir -p $(dir $@)
	$(CC) -shared -o $@ $(OBJS) $(LDFLAGS) $(LIBS)
	@echo "built $@ (dll)"

# Compiling the adapter without the stack under it, so this branch can be exercised on a
# machine that has only the cross-compiler. It proves the sources are portable; it does
# not prove the core loads.
objs: $(OBJS)
	@echo "built $(words $(OBJS)) objects for windows"

frontend:
	@echo "frontend is a Linux verification target; use platform=unix" >&2
	@exit 1

clean:
	rm -rf $(OBJ_DIR) $(TARGET)
else ifeq ($(platform),vita)
# Vita still ships a single archive containing the complete stack.
all: $(TARGET)
$(TARGET): $(OBJS) $(MIDP_OUT)/bin/arm/libjvm.a $(JC_OUT)/lib/libjavacall.a
	rm -f $@
	# D: deterministic, so the archive does not carry the build time and the builder's
	# uid. Without it these five members alone left the .a differing between two builds
	# whose every object was identical. See gcc.gmk's AR_FLAGS for the rest of the stack.
	$(AR) rcsD $@ $(OBJS)
	AR=$(AR) RANLIB=$(PREFIX)ranlib $(ROOT)/scripts/mergelib $@ \
	    $(MIDP_OUT)/bin/arm/libjvm.a $(JC_OUT)/lib/libjavacall.a
	@echo "built $@ (whole stack)"

frontend:
	@echo "frontend is a Linux verification target; use platform=unix" >&2
	@exit 1

clean:
	rm -rf $(OBJ_DIR) $(TARGET)
else
# The old names are compatibility links, refreshed on every explicit invocation.
# The actual archives/binaries are never shared between architectures.
all: $(TARGET)
ifeq ($(SHARED),1)
	ln -sfnT $(TARGET) micromidp_libretro.so
else
	ln -sfnT $(TARGET) micromidp_libretro.a
endif

ifeq ($(SHARED),1)
$(TARGET): $(OBJS) $(STACK_LIBS)
	@if [ "$(LINUX_PIC)" != "1" ]; then \
	    echo "SHARED=1 needs LINUX_PIC=1 -- the stack under the core must be PIC" >&2; \
	    echo "  build it with: LINUX_PIC=1 scripts/build-phoneme-linux.sh" >&2; \
	    exit 1; \
	fi
	$(CC) -shared -Wl,--no-undefined -o $@ $(OBJS) $(LDFLAGS) $(LIBS)
	@echo "built $@ (shared)"
else
$(TARGET): $(OBJS)
	# rcsD for the same reason as the vita branch above: deterministic, so the archive
	# carries no build time or uid. It is a no-op where ar already defaults to
	# deterministic (this host does) and it is not a no-op everywhere -- a native build
	# on an SBC uses that distribution's binutils, not this one's.
	# microMIDP: removed first, because "ar r" only adds and replaces. A psg build after an
	# mss build would otherwise keep synth_mss.o in the archive and link it.
	rm -f $@
	$(AR) rcsD $@ $(OBJS)
	@echo "built $@"
endif

frontend: all $(FRONTEND)
	ln -sfnT $(FRONTEND) test_frontend_pme

# Exercise the loader path used by desktop RetroArch. Unlike frontend, this binary does
# not link the core or its stack; it resolves the libretro API from the shared object.
dynamic-frontend: all $(DYNAMIC_FRONTEND)
	ln -sfnT $(DYNAMIC_FRONTEND) test_frontend_dynamic

$(FRONTEND): test/test_frontend.c $(TARGET) $(STACK_LIBS) $(FLAGS_STAMP)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -DVITAKVM_STATIC_CORE -o $@ $< $(TARGET) $(LIBS)
	@bash -c '. "$(ROOT)/scripts/lib/build-guard.sh"; vkvm_check_elf32 "$(PREFIX)" "$(RUNNER_CPU)" "$@"'
	@echo "built $@"

$(DYNAMIC_FRONTEND): test/test_frontend.c $(TARGET) $(FLAGS_STAMP)
	@if [ "$(SHARED)" != "1" ]; then \
	    echo "dynamic-frontend needs SHARED=1 LINUX_PIC=1" >&2; \
	    exit 1; \
	fi
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< -ldl
	@bash -c '. "$(ROOT)/scripts/lib/build-guard.sh"; vkvm_check_elf32 "$(PREFIX)" "$(RUNNER_CPU)" "$@"'
	@echo "built $@"

# Never remove another architecture's artifacts or its compatibility links.
clean:
	rm -rf $(OBJ_DIR) $(TARGET) $(FRONTEND) $(DYNAMIC_FRONTEND)
	@if [ "$$(readlink micromidp_libretro.a)" = "$(TARGET)" ]; then rm -f micromidp_libretro.a; fi
	@if [ "$$(readlink micromidp_libretro.so)" = "$(TARGET)" ]; then rm -f micromidp_libretro.so; fi
	@if [ "$$(readlink test_frontend_pme)" = "$(FRONTEND)" ]; then rm -f test_frontend_pme; fi
	@if [ "$$(readlink test_frontend_dynamic)" = "$(DYNAMIC_FRONTEND)" ]; then rm -f test_frontend_dynamic; fi
endif

print-config:
	@printf '%s\n' 'platform=$(platform)' 'PREFIX=$(PREFIX)' 'OBJ_DIR=$(OBJ_DIR)' \
	    'TARGET=$(TARGET)' 'MIDP_OUT=$(MIDP_OUT)' 'CLDC_DIST=$(CLDC_DIST)' \
	    'VKVM_SYNTH=$(VKVM_SYNTH)' 'AUDIO_RATE=$(AUDIO_RATE)' \
	    'CFLAGS=$(CFLAGS)' 'LDFLAGS=$(LDFLAGS)'

input-test:
	cc -std=c99 -Wall -Wextra -Iinclude -I$(ROOT)/javacall/interface/midp \
	    -o /tmp/micromidp-libretro-input-test src/libretro_input.c test/test_input.c
	/tmp/micromidp-libretro-input-test

.PHONY: all objs frontend dynamic-frontend input-test clean FORCE print-config
