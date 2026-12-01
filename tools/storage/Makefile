LITTLEFS_DIR ?= ../../vendor/littlefs
CC ?= cc
CFLAGS ?= -O2 -g -Wall -Wextra
INCLUDES = -Ihost/include -I$(LITTLEFS_DIR) -I../../targets/rp2350/include
DEFS = -include host/host_config.h -D_DEFAULT_SOURCE -D__flash_binary_end=storage_flash_binary_end
LDFLAGS += -Wl,--defsym,storage_flash_binary_end=storage_flash+0x100000
COMMON = $(CFLAGS) $(DEFS) $(INCLUDES) -std=c11 -include host/test_symbols.h
LFS_FLASH_SRC ?= ../../targets/rp2350/src/lfs_flash.c
SOURCES = host/test_storage.c host/host_runtime.c $(LFS_FLASH_SRC) $(LITTLEFS_DIR)/lfs.c $(LITTLEFS_DIR)/lfs_util.c
HEADERS = host/test_symbols.h host/host_config.h host/include/storage_host.h host/include/vkvm_core1.h \
	host/include/hardware/flash.h host/include/hardware/sync.h host/include/pico/flash.h \
	host/include/pico/multicore.h host/include/pico/stdio.h host/include/pico/stdlib.h \
	../../targets/rp2350/include/vkvm_fs.h $(LITTLEFS_DIR)/lfs.h $(LITTLEFS_DIR)/lfs_util.h

.PHONY: all test sanitize clean
all: storage-test-normal

storage-test-normal: $(SOURCES) $(HEADERS) Makefile
	$(CC) $(COMMON) $(LDFLAGS) -o $@ $(SOURCES)

test: storage-test-normal
	@set -eu; for case in blank preserve corrupt tail rename rename-fail close; do echo "storage: $$case"; ./storage-test-normal $$case; done

storage-test-sanitize: $(SOURCES) $(HEADERS) Makefile
	$(CC) $(COMMON) -fsanitize=address,undefined -fno-omit-frame-pointer $(LDFLAGS) -fsanitize=address,undefined -o $@ $(SOURCES)

sanitize: storage-test-sanitize
	@set -eu; for case in blank preserve corrupt tail rename rename-fail close; do echo "storage-sanitize: $$case"; ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 ./storage-test-sanitize $$case; done

clean:
	rm -f storage-test-normal storage-test-sanitize
