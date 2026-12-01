ROOT := ../..
OUT := $(ROOT)/build/font-tests
COMMON := $(ROOT)/javacall/implementation/common
CPPFLAGS += -I$(ROOT)/javacall/interface -I$(ROOT)/javacall/interface/midp \
            -I$(ROOT)/javacall/implementation/linux_x86 -I$(COMMON)
CFLAGS ?= -O2 -g
CFLAGS += -std=c99 -Wall -Wextra -Werror
SOURCES := $(ROOT)/tools/test_japanese_font.c $(COMMON)/font_japanese.c \
           $(ROOT)/javacall/implementation/midp/font.c $(COMMON)/font_system.c \
           $(COMMON)/font_japanese_pack.c

.PHONY: test sanitize
test: $(OUT)/runtime
	$(OUT)/runtime

$(OUT)/runtime: $(SOURCES) $(COMMON)/vkvm_font_bitmap.h $(COMMON)/vkvm_font.h
	mkdir -p $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOURCES) -o $@

sanitize:
	mkdir -p $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -O1 -fsanitize=address,undefined -fno-omit-frame-pointer $(SOURCES) -o $(OUT)/runtime-sanitize
	$(OUT)/runtime-sanitize
