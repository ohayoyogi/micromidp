## micromidp-linuxdev: microMIDP on fbdev/evdev, Wayland, or a simulated panel.
## Build the stack first with scripts/build-phoneme-linux.sh. See docs/LINUX-DEVICE.md.
##
##   make            the frontend, for the stack's ABI (armhf on ARM hosts, i386 on x86)
##   make test       unit tests of the device-independent parts, with the host compiler
##   make smoke      run a MIDlet on the simulated panel and check the screen and keys
.DEFAULT_GOAL := all
.DELETE_ON_ERROR:
ROOT     := ../..
PHONEME  := $(ROOT)
JAVACALL := $(ROOT)/javacall/implementation/common
CFLAGS   ?= -O2

include $(ROOT)/scripts/lib/linux-config.mk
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

LINUXDEV_BUILD_ROOT ?= $(abspath $(ROOT)/build/linuxdev)
OUT      := $(abspath $(LINUXDEV_BUILD_ROOT)/$(LINUX_ARCH)$(LINUX_OUT_SUFFIX))
OBJ_DIR  := $(OUT)/obj
TARGET   := $(OUT)/micromidp-linuxdev
JC_OUT   := $(JAVACALL_OUTPUT_DIR)
PCSL_OUT := $(PCSL_OUTPUT_DIR)/javacall_$(RUNNER_CPU)
MIDP_OUT := $(MIDP_OUTPUT_DIR)
CLDC_DIST := $(CLDC_DIST_DIR)

CC := $(PREFIX)gcc
# WAYLAND=auto enables the backend only when the *target* client library links and
# host scanner/protocol XML are available. WAYLAND=1 makes missing dependencies fatal;
# WAYLAND=0 keeps a frontend with no Wayland dependency. The link probe prevents host
# pkg-config metadata from silently enabling a cross build against the wrong ABI.
WAYLAND ?= auto
PKG_CONFIG ?= $(if $(shell command -v $(PREFIX)pkg-config 2>/dev/null),$(PREFIX)pkg-config,pkg-config)
WAYLAND_SCANNER ?= wayland-scanner
WAYLAND_PROTOCOLS_DIR ?= $(shell $(PKG_CONFIG) --variable=pkgdatadir wayland-protocols 2>/dev/null)
XDG_SHELL_XML ?= $(WAYLAND_PROTOCOLS_DIR)/stable/xdg-shell/xdg-shell.xml
# Optional: with both, the window renders at the output's fractional scale (wayland-protocols
# 1.31 or later). Without them the frontend falls back to integer wl_output scales.
VIEWPORTER_XML ?= $(WAYLAND_PROTOCOLS_DIR)/stable/viewporter/viewporter.xml
FRACTIONAL_SCALE_XML ?= $(WAYLAND_PROTOCOLS_DIR)/staging/fractional-scale/fractional-scale-v1.xml
ifeq ($(filter auto 0 1,$(WAYLAND)),)
  $(error WAYLAND must be auto, 0 or 1)
endif
WAYLAND_ENABLED := 0
ifneq ($(WAYLAND),0)
  WAYLAND_CFLAGS := $(shell $(PKG_CONFIG) --cflags wayland-client 2>/dev/null)
  WAYLAND_LIBS := $(shell $(PKG_CONFIG) --libs wayland-client 2>/dev/null)
  WAYLAND_AVAILABLE := $(shell $(PKG_CONFIG) --exists wayland-client 2>/dev/null && \
      command -v $(WAYLAND_SCANNER) >/dev/null 2>&1 && test -f '$(XDG_SHELL_XML)' && \
      printf '%s\n' '#include <wayland-client.h>' \
      'int main(void) { return wl_display_connect(0) == 0; }' | \
      $(CC) $(CPPFLAGS) $(CFLAGS) $(RUNNER_CFLAGS) $(WAYLAND_CFLAGS) $(LDFLAGS) \
      -x c - -o /dev/null $(WAYLAND_LIBS) >/dev/null 2>&1 && echo 1)
  ifeq ($(WAYLAND_AVAILABLE),1)
    WAYLAND_ENABLED := 1
  else ifeq ($(WAYLAND),1)
    $(error WAYLAND=1 needs target wayland-client pkg-config metadata/libraries, host wayland-scanner and xdg-shell.xml; set PKG_CONFIG_LIBDIR/PKG_CONFIG_SYSROOT_DIR when cross compiling)
  endif
endif
override CFLAGS += -std=gnu99 -Wall -Wno-unused-function -Wno-format-truncation $(RUNNER_CFLAGS)
override LDFLAGS += $(RUNNER_CFLAGS)
# The synthesiser's rate, fixed at build time (audio_synth.c). 48000 is what ALSA hardware
# devices most often run at natively; "default" and plughw resample anything else.
AUDIO_RATE ?= 48000
override CPPFLAGS += -DVKVM_AUDIO_RATE=$(AUDIO_RATE)
# The synthesiser behind vkvm_synth.h (docs/AUDIO.md):
#   psg  jsr135_mmapi/synth.c, already inside libjavacall.a (the default)
#   mss  micro-smaf-synth from MSS_DIR, through targets/common/synth_mss.c, linked ahead of
#        libjavacall.a so that the archive's synth.o is never pulled in. It plays SMAF (.mmf)
#        too, and reads a replacement voice profile from $$VKVM_MSS_PROFILE when it starts.
# The phoneME stack is the same for both.
VKVM_SYNTH ?= psg
MSS_OBJS :=
ifeq ($(VKVM_SYNTH),mss)
  MSS_DIR ?= $(ROOT)/third_party/micro-smaf-synth
  ifeq ($(wildcard $(MSS_DIR)/mss.mk),)
    $(error VKVM_SYNTH=mss needs MSS_DIR pointing at a micro-smaf-synth checkout (no $(MSS_DIR)/mss.mk); scripts/fetch-micro-smaf-synth.sh fetches one)
  endif
  include $(MSS_DIR)/mss.mk
  # Sixteen FM voices is the engine's design point. The arena holds the per-voice state and
  # the compiled clip, 8 bytes an event; 256 KiB matches the Linux media pool, so a clip
  # MMAPI can hold is never refused for want of arena.
  VKVM_SYNTH_VOICES ?= 16
  VKVM_SYNTH_ARENA_BYTES ?= 262144
  override CPPFLAGS += -DVKVM_SYNTH_MSS=1 -DVKVM_MSS_PROFILE_FILE=1 \
      -DVKVM_SYNTH_VOICES=$(VKVM_SYNTH_VOICES) -DVKVM_SYNTH_ARENA_BYTES=$(VKVM_SYNTH_ARENA_BYTES) \
      -I$(MSS_INCLUDE_DIR)
  MSS_OBJS := $(OBJ_DIR)/common/synth_mss.o \
      $(patsubst %.c,$(OBJ_DIR)/mss/%.o,$(notdir $(MSS_SOURCES)))
else ifneq ($(VKVM_SYNTH),psg)
  $(error VKVM_SYNTH must be psg or mss)
endif
override CPPFLAGS += -Isrc -I$(ROOT)/targets/common/include \
    -I$(ROOT)/javacall/implementation/jsr135_mmapi \
    -I$(JAVACALL) -I$(JC_OUT)/inc -I$(ROOT)/javacall/interface/midp \
    -I$(PHONEME)/midp/src/ams/ams_base_cldc/include -I$(PHONEME)/midp/src/ams/ams_base/include \
    -I$(PHONEME)/midp/src/ams/suitestore/task_manager_api/include \
    -I$(PHONEME)/midp/src/ams/suitestore/common_api/include \
    -I$(PHONEME)/midp/src/core/string/include \
    -I$(PHONEME)/midp/src/core/global_status/include \
    -I$(PHONEME)/midp/src/core/storage/include \
    -I$(PHONEME)/pcsl/types -I$(PHONEME)/pcsl/string \
    -I$(PHONEME)/pcsl/string/utf16 -I$(PCSL_OUT)/inc \
    -I$(MIDP_OUT)/generated -I$(CLDC_DIST)/include

# Device-independent modules: also built natively by `make test`.
CORE_SRCS := ldev_keys.c ldev_keymap.c ldev_input.c ldev_policy.c ldev_surface.c \
    ldev_cmd.c ldev_evdev.c ldev_log.c ldev_audio.c ldev_dialog_protocol.c ldev_dialog.c ldev_softkeys_protocol.c
SRCS := $(CORE_SRCS) ldev_softkeys.c ldev_display.c ldev_fbdev.c ldev_sim.c main.c \
    ldev_feedback.c ldev_feedback_evdev.c ldev_feedback_dbus.c ldev_annunciator.c ldev_wakeup.c
ifeq ($(WAYLAND_ENABLED),1)
  SRCS += ldev_wayland.c
  override CPPFLAGS += -DLDEV_WAYLAND $(WAYLAND_CFLAGS) -I$(OBJ_DIR)
  WAYLAND_OBJS := $(OBJ_DIR)/xdg-shell-protocol.o
  ifneq ($(and $(wildcard $(VIEWPORTER_XML)),$(wildcard $(FRACTIONAL_SCALE_XML))),)
    override CPPFLAGS += -DLDEV_WAYLAND_FRACTIONAL
    WAYLAND_OBJS += $(OBJ_DIR)/viewporter-protocol.o $(OBJ_DIR)/fractional-scale-v1-protocol.o
    WAYLAND_HEADERS := $(OBJ_DIR)/viewporter-client-protocol.h \
        $(OBJ_DIR)/fractional-scale-v1-client-protocol.h
  endif
endif
OBJS := $(addprefix $(OBJ_DIR)/,$(SRCS:.c=.o)) $(OBJ_DIR)/common/vkvm_ams.o \
    $(OBJ_DIR)/common/audio_synth.o $(OBJ_DIR)/common/vkvm_dialog.o $(OBJ_DIR)/common/vkvm_dialog_queue.o $(WAYLAND_OBJS) \
    $(MSS_OBJS)
HEADERS := $(wildcard src/*.h $(ROOT)/targets/common/include/*.h $(JAVACALL)/*.h) \
    $(if $(MSS_INCLUDE_DIR),$(wildcard $(MSS_INCLUDE_DIR)/mss/*.h))
FLAGS_STAMP := $(OBJ_DIR)/.flags

STACK_LIBS := $(MIDP_OUT)/bin/$(RUNNER_CPU)/libjvm.a $(JC_OUT)/lib/libjavacall.a \
    $(addprefix $(PCSL_OUT)/lib/libpcsl_,file.a memory.a network.a print.a string.a escfilenames.a)
# -ldl: libasound.so.2 is dlopen()ed by ldev_audio.c, never linked.
LIBS := -Wl,--start-group $(STACK_LIBS) -Wl,--end-group -lpthread -ldl -lm
ifeq ($(WAYLAND_ENABLED),1)
  LIBS += $(WAYLAND_LIBS)
endif

all: $(TARGET)
	ln -sfnT $(TARGET) micromidp-linuxdev

$(FLAGS_STAMP): FORCE
	@mkdir -p $(OBJ_DIR)
	@printf '%s\n' '$(CC)' '$(CFLAGS)' '$(CPPFLAGS)' '$(LDFLAGS)' '$(LIBS)' > $@.tmp
	@cmp -s $@.tmp $@ && rm -f $@.tmp || mv -f $@.tmp $@

$(OBJ_DIR)/%.o: src/%.c $(FLAGS_STAMP) $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(OBJ_DIR)/common/%.o: $(ROOT)/targets/common/%.c $(FLAGS_STAMP) $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

# The engine is C11 (stdatomic) and keeps its own warnings; only the ABI and optimisation
# flags are carried over from this build.
$(OBJ_DIR)/mss/%.o: $(MSS_DIR)/src/%.c $(FLAGS_STAMP) $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) -I$(MSS_INCLUDE_DIR) $(filter-out -std=% -W%,$(CFLAGS)) $(MSS_CFLAGS) -c -o $@ $<

$(OBJ_DIR)/xdg-shell-client-protocol.h: $(XDG_SHELL_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(OBJ_DIR)/xdg-shell-protocol.c: $(XDG_SHELL_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

$(OBJ_DIR)/viewporter-client-protocol.h: $(VIEWPORTER_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(OBJ_DIR)/viewporter-protocol.c: $(VIEWPORTER_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

$(OBJ_DIR)/fractional-scale-v1-client-protocol.h: $(FRACTIONAL_SCALE_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(OBJ_DIR)/fractional-scale-v1-protocol.c: $(FRACTIONAL_SCALE_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

$(OBJ_DIR)/ldev_wayland.o: $(OBJ_DIR)/xdg-shell-client-protocol.h $(WAYLAND_HEADERS)
$(OBJ_DIR)/%-protocol.o: $(OBJ_DIR)/%-protocol.c $(FLAGS_STAMP)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(TARGET): $(OBJS) $(STACK_LIBS)
	$(CC) $(LDFLAGS) -o $@ $(OBJS) $(LIBS)
	@bash -c '. "$(ROOT)/scripts/lib/build-guard.sh"; vkvm_check_elf32 "$(PREFIX)" "$(RUNNER_CPU)" "$@"'
	@echo "built $@"

# The runtime directory the frontend reads: lib/ and appdb/ as in the libretro package.
RUNTIME := $(OUT)/runtime
runtime: all
	rm -rf $(RUNTIME)
	mkdir -p $(RUNTIME)
	cp -a $(MIDP_OUT)/lib $(MIDP_OUT)/appdb $(RUNTIME)/
	cp $(MIDP_OUT)/bin/$(RUNNER_CPU)/jwc_properties.ini $(ROOT)/targets/libretro/system/manager.jad \
	    $(RUNTIME)/lib/
	cp -a keymaps $(RUNTIME)/
	cp $(TARGET) $(RUNTIME)/
	@echo "runtime in $(RUNTIME)"

# Unit tests: no VM and no phoneME build needed. Built twice -- with the host compiler, and
# with the stack's compiler so the target's struct input_event layout is the one decoded
# (32-bit time on armhf/i386). The second run needs the host to execute that ABI, which
# the stack build already requires.
TEST_SRCS := test/test_unit.c $(addprefix src/,$(CORE_SRCS)) \
    src/ldev_display.c src/ldev_sim.c src/ldev_fbdev.c $(ROOT)/targets/common/vkvm_dialog.c
# The host filesystem may use inode numbers that do not fit 32-bit readdir.
TEST_FLAGS := -D_FILE_OFFSET_BITS=64 -std=gnu99 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation \
    -Isrc -I$(ROOT)/javacall/interface/midp -I$(ROOT)/targets/common/include
TEST_LIBS := -lpthread -ldl
test:
	@mkdir -p $(OUT)/test
	cc $(TEST_FLAGS) -o $(OUT)/test/wakeup-host test/test_wakeup.c src/ldev_wakeup.c -lpthread
	$(OUT)/test/wakeup-host
	$(CC) $(TEST_FLAGS) $(RUNNER_CFLAGS) -o $(OUT)/test/wakeup-target test/test_wakeup.c src/ldev_wakeup.c -lpthread
	$(OUT)/test/wakeup-target
	cc $(TEST_FLAGS) -o $(OUT)/test/feedback-host test/test_feedback.c src/ldev_feedback.c
	$(OUT)/test/feedback-host
	$(CC) $(TEST_FLAGS) $(RUNNER_CFLAGS) -o $(OUT)/test/feedback-target test/test_feedback.c src/ldev_feedback.c
	$(OUT)/test/feedback-target
	cc $(TEST_FLAGS) -o $(OUT)/test/feedback-evdev-host test/test_feedback_evdev.c src/ldev_feedback_evdev.c
	$(OUT)/test/feedback-evdev-host
	$(CC) $(TEST_FLAGS) $(RUNNER_CFLAGS) -o $(OUT)/test/feedback-evdev-target test/test_feedback_evdev.c src/ldev_feedback_evdev.c
	$(OUT)/test/feedback-evdev-target
	cc $(TEST_FLAGS) -o $(OUT)/test/unit-host $(TEST_SRCS) $(TEST_LIBS)
	$(OUT)/test/unit-host keymaps
	$(CC) $(TEST_FLAGS) $(RUNNER_CFLAGS) -o $(OUT)/test/unit-target $(TEST_SRCS) $(TEST_LIBS)
	$(OUT)/test/unit-target keymaps
	cc $(TEST_FLAGS) -I$(ROOT)/javacall/implementation/linux_x86 -I$(ROOT)/javacall/interface -I$(ROOT)/javacall/interface/common -I$(ROOT)/midp/src/events/eventqueue/include -I$(ROOT)/midp/src/events/eventqueue_port/include -I$(ROOT)/cldc/src/vm/share/natives -I$(ROOT)/cldc/src/vm/cpu/c -I$(ROOT)/pcsl/types -I$(ROOT)/pcsl/string -I$(ROOT)/pcsl/string/utf16 -o $(OUT)/test/dialog-queue-host test/test_dialog_queue.c $(ROOT)/targets/common/vkvm_dialog_queue.c
	$(OUT)/test/dialog-queue-host
	$(CC) $(TEST_FLAGS) $(RUNNER_CFLAGS) -I$(ROOT)/javacall/implementation/linux_x86 -I$(ROOT)/javacall/interface -I$(ROOT)/javacall/interface/common -I$(ROOT)/midp/src/events/eventqueue/include -I$(ROOT)/midp/src/events/eventqueue_port/include -I$(ROOT)/cldc/src/vm/share/natives -I$(ROOT)/cldc/src/vm/cpu/c -I$(ROOT)/pcsl/types -I$(ROOT)/pcsl/string -I$(ROOT)/pcsl/string/utf16 -o $(OUT)/test/dialog-queue-target test/test_dialog_queue.c $(ROOT)/targets/common/vkvm_dialog_queue.c
	$(OUT)/test/dialog-queue-target
	cc $(TEST_FLAGS) -I$(ROOT)/javacall/implementation/linux_x86 -I$(ROOT)/javacall/interface -I$(ROOT)/javacall/interface/common -o $(OUT)/test/softkeys-host test/test_softkeys.c src/ldev_softkeys.c src/ldev_softkeys_protocol.c src/ldev_dialog_protocol.c $(ROOT)/targets/common/vkvm_softkeys.c
	$(OUT)/test/softkeys-host
	$(CC) $(TEST_FLAGS) $(RUNNER_CFLAGS) -I$(ROOT)/javacall/implementation/linux_x86 -I$(ROOT)/javacall/interface -I$(ROOT)/javacall/interface/common -o $(OUT)/test/softkeys-target test/test_softkeys.c src/ldev_softkeys.c src/ldev_softkeys_protocol.c src/ldev_dialog_protocol.c $(ROOT)/targets/common/vkvm_softkeys.c
	$(OUT)/test/softkeys-target

# The Java handoff test uses the built MIDP classes, but runs on the host JVM.
test-dialog-pending:
	@test -n "$(JDK8)" || { echo 'set JDK8'; exit 1; }
	@mkdir -p $(OUT)/test/dialog-pending
	$(JDK8)/bin/javac -cp $(MIDP_OUT)/classes.zip -d $(OUT)/test/dialog-pending test/DialogPendingTest.java
	$(JDK8)/bin/java -cp $(OUT)/test/dialog-pending:$(MIDP_OUT)/classes.zip com.sun.midp.chameleon.input.DialogPendingTest

SMOKE_JAR ?= $(ROOT)/out/size.jar
SMOKE_RMS_JAR ?= $(ROOT)/out/rms.jar
SMOKE_AUDIO_JAR ?= $(ROOT)/out/audiotest.jar
SMOKE_IME_JAR ?= $(ROOT)/out/imeprobe.jar
SMOKE_SOFTKEY_JAR ?= $(ROOT)/out/softkeyprobe.jar
smoke: runtime
	python3 test/smoke.py --runtime $(RUNTIME) --jar $(SMOKE_JAR) $(if $(wildcard $(SMOKE_RMS_JAR)),--rms-jar $(SMOKE_RMS_JAR)) \
	    $(if $(wildcard $(SMOKE_AUDIO_JAR)),--audio-jar $(SMOKE_AUDIO_JAR)) --ime-jar $(SMOKE_IME_JAR) --work $(OUT)/smoke
	python3 test/softkeys_smoke.py $(RUNTIME) $(OUT)/softkeys-smoke $(SMOKE_SOFTKEY_JAR) $(SMOKE_JAR)

clean:
	rm -rf $(OUT)
	@if [ "$$(readlink micromidp-linuxdev)" = "$(TARGET)" ]; then rm -f micromidp-linuxdev; fi

print-config:
	@printf '%s\n' 'PREFIX=$(PREFIX)' 'OUT=$(OUT)' 'LINUX_OUT=$(LINUX_OUT)' 'CFLAGS=$(CFLAGS)' \
	    'WAYLAND=$(WAYLAND)' 'WAYLAND_ENABLED=$(WAYLAND_ENABLED)' 'PKG_CONFIG=$(PKG_CONFIG)' \
	    'XDG_SHELL_XML=$(XDG_SHELL_XML)'

.PHONY: all runtime test test-dialog-pending smoke clean print-config FORCE
