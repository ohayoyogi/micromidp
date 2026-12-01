# Host-only regression tests for the shared 3D rasteriser (docs/SOFT3D.md).
SOFT3D_DIR = ../../javacall/implementation/soft3d
CFLAGS   ?= -std=c99 -O2 -Wall -Wextra -Wdouble-promotion -Werror -I$(SOFT3D_DIR)
SRC       = soft3d-test.c $(SOFT3D_DIR)/soft3d.c
M3D_SRC   = $(SOFT3D_DIR)/micro3d.c $(SOFT3D_DIR)/soft3d.c

all: soft3d-test micro3d-test m3dview

micro3d-test: micro3d-test.c $(M3D_SRC) $(SOFT3D_DIR)/vkvm_micro3d.h $(SOFT3D_DIR)/vkvm_soft3d.h
	$(CC) $(CFLAGS) -o $@ micro3d-test.c $(M3D_SRC) -lm

m3dview: m3dview.c $(M3D_SRC) $(SOFT3D_DIR)/vkvm_micro3d.h $(SOFT3D_DIR)/vkvm_soft3d.h
	$(CC) $(CFLAGS) -o $@ m3dview.c $(M3D_SRC) -lm

soft3d-test: $(SRC) $(SOFT3D_DIR)/vkvm_soft3d.h
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm

test: soft3d-test micro3d-test
	./soft3d-test
	./micro3d-test

sanitize: $(SRC) $(SOFT3D_DIR)/vkvm_soft3d.h
	$(CC) -std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-omit-frame-pointer -I$(SOFT3D_DIR) -o soft3d-test-sanitize $(SRC) -lm
	./soft3d-test-sanitize
	$(CC) -std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-omit-frame-pointer -I$(SOFT3D_DIR) -o micro3d-test-sanitize \
	    micro3d-test.c $(M3D_SRC) -lm
	./micro3d-test-sanitize

clean:
	rm -f soft3d-test soft3d-test-sanitize micro3d-test micro3d-test-sanitize m3dview

.PHONY: all test sanitize clean
