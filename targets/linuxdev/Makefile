## micromidp-linuxdev: microMIDP on a Linux framebuffer and evdev, or a simulated panel.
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
override CFLAGS += -std=gnu99 -Wall -Wno-unused-function -Wno-format-truncation $(RUNNER_CFLAGS)
override LDFLAGS += $(RUNNER_CFLAGS)
# The synthesiser's rate, fixed at build time (audio_synth.c). 48000 is what ALSA hardware
# devices most often run at natively; "default" and plughw resample anything else.
AUDIO_RATE ?= 48000
override CPPFLAGS += -DVKVM_AUDIO_RATE=$(AUDIO_RATE)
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
    ldev_cmd.c ldev_evdev.c ldev_log.c ldev_audio.c
SRCS := $(CORE_SRCS) ldev_display.c ldev_fbdev.c ldev_sim.c main.c
OBJS := $(addprefix $(OBJ_DIR)/,$(SRCS:.c=.o)) $(OBJ_DIR)/common/vkvm_ams.o \
    $(OBJ_DIR)/common/audio_synth.o
HEADERS := $(wildcard src/*.h $(ROOT)/targets/common/include/*.h $(JAVACALL)/*.h)
FLAGS_STAMP := $(OBJ_DIR)/.flags

STACK_LIBS := $(MIDP_OUT)/bin/$(RUNNER_CPU)/libjvm.a $(JC_OUT)/lib/libjavacall.a \
    $(addprefix $(PCSL_OUT)/lib/libpcsl_,file.a memory.a network.a print.a string.a escfilenames.a)
# -ldl: libasound.so.2 is dlopen()ed by ldev_audio.c, never linked.
LIBS := -Wl,--start-group $(STACK_LIBS) -Wl,--end-group -lpthread -ldl -lm

all: $(TARGET)
	ln -sfnT $(TARGET) micromidp-linuxdev

$(FLAGS_STAMP): FORCE
	@mkdir -p $(OBJ_DIR)
	@printf '%s\n' '$(CC)' '$(CFLAGS)' '$(CPPFLAGS)' '$(LDFLAGS)' > $@.tmp
	@cmp -s $@.tmp $@ && rm -f $@.tmp || mv -f $@.tmp $@

$(OBJ_DIR)/%.o: src/%.c $(FLAGS_STAMP) $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(OBJ_DIR)/common/%.o: $(ROOT)/targets/common/%.c $(FLAGS_STAMP) $(HEADERS)
	@mkdir -p $(dir $@)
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
TEST_SRCS := test/test_unit.c $(addprefix src/,$(CORE_SRCS))
TEST_FLAGS := -std=gnu99 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation \
    -Isrc -I$(ROOT)/javacall/interface/midp -I$(ROOT)/targets/common/include
TEST_LIBS := -lpthread -ldl
test:
	@mkdir -p $(OUT)/test
	cc $(TEST_FLAGS) -o $(OUT)/test/unit-host $(TEST_SRCS) $(TEST_LIBS)
	$(OUT)/test/unit-host keymaps
	$(CC) $(TEST_FLAGS) $(RUNNER_CFLAGS) -o $(OUT)/test/unit-target $(TEST_SRCS) $(TEST_LIBS)
	$(OUT)/test/unit-target keymaps

SMOKE_JAR ?= $(ROOT)/out/size.jar
SMOKE_RMS_JAR ?= $(ROOT)/out/rms.jar
SMOKE_AUDIO_JAR ?= $(ROOT)/out/audiotest.jar
smoke: runtime
	python3 test/smoke.py --runtime $(RUNTIME) --jar $(SMOKE_JAR) $(if $(wildcard $(SMOKE_RMS_JAR)),--rms-jar $(SMOKE_RMS_JAR)) \
	    $(if $(wildcard $(SMOKE_AUDIO_JAR)),--audio-jar $(SMOKE_AUDIO_JAR)) --work $(OUT)/smoke

clean:
	rm -rf $(OUT)
	@if [ "$$(readlink micromidp-linuxdev)" = "$(TARGET)" ]; then rm -f micromidp-linuxdev; fi

print-config:
	@printf '%s\n' 'PREFIX=$(PREFIX)' 'OUT=$(OUT)' 'LINUX_OUT=$(LINUX_OUT)' 'CFLAGS=$(CFLAGS)'

.PHONY: all runtime test smoke clean print-config FORCE
