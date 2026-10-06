# Host-only. The synthesiser is portable C, so it is built and heard here before any board
# is involved -- see docs/AUDIO.md, W1.
SYNTH_DIR = ../../javacall/implementation/jsr135_mmapi
CFLAGS   ?= -std=c99 -O2 -Wall -Wextra -I$(SYNTH_DIR)

all: midi2wav synth-stress tonecontrol-test

midi2wav: midi2wav.c $(SYNTH_DIR)/synth.c
	$(CC) $(CFLAGS) -o $@ $^

# Two threads on one synth, which is the arrangement on the boards.
synth-stress: synth-stress.c $(SYNTH_DIR)/synth.c
	$(CC) $(CFLAGS) -o $@ $^ -lpthread

tonecontrol-test: tonecontrol-test.c $(SYNTH_DIR)/synth.c
	$(CC) $(CFLAGS) -o $@ $^

test: tonecontrol-test
	./tonecontrol-test

sanitize: tonecontrol-test.c $(SYNTH_DIR)/synth.c
	$(CC) -std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-omit-frame-pointer -I$(SYNTH_DIR) -o tonecontrol-test-sanitize $^
	./tonecontrol-test-sanitize

#
# The race test only means something under a race detector, so this is the target that
# counts. See docs/AUDIO.md for the acceptance condition (60 seconds, no warnings).
#
# THE PREINIT SHIM IS NOT OPTIONAL ON UBUNTU 20.04 ARM64. That packaging ships libtsan.a
# but not libtsan_preinit.o, and gcc names that file directly, so -fsanitize=thread fails
# at link with "cannot find libtsan_preinit.o" and looks like the sanitiser is unavailable.
# It is three lines -- register __tsan_init in .preinit_array -- so it is generated here
# rather than being a reason to skip the only test that can find these bugs.
#
TSAN_CFLAGS = -std=c99 -O1 -g -Wall -Wextra -fsanitize=thread -I$(SYNTH_DIR)

tsan: tsan-shim/libtsan_preinit.o
	$(CC) $(TSAN_CFLAGS) -B tsan-shim/ -o synth-stress-tsan \
	    synth-stress.c $(SYNTH_DIR)/synth.c -lpthread
	@echo "built synth-stress-tsan; run './synth-stress-tsan 60'"

tsan-shim/libtsan_preinit.o:
	@mkdir -p tsan-shim
	@printf 'extern void __tsan_init(void);\n__attribute__((section(".preinit_array"), used))\nstatic void (*p)(void) = __tsan_init;\n' > tsan-shim/preinit.c
	$(CC) -c -o $@ tsan-shim/preinit.c

clean:
	rm -rf midi2wav synth-stress synth-stress-tsan tonecontrol-test tonecontrol-test-sanitize tsan-shim
.PHONY: all clean tsan test sanitize
