# Host-only regression tests for the shared 3D rasteriser (docs/SOFT3D.md).
SOFT3D_DIR = ../../javacall/implementation/soft3d
CFLAGS   ?= -std=c99 -O2 -Wall -Wextra -Wdouble-promotion -Werror -I$(SOFT3D_DIR)
SRC       = soft3d-test.c $(SOFT3D_DIR)/soft3d.c

all: soft3d-test

soft3d-test: $(SRC) $(SOFT3D_DIR)/vkvm_soft3d.h
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm

test: soft3d-test
	./soft3d-test

sanitize: $(SRC) $(SOFT3D_DIR)/vkvm_soft3d.h
	$(CC) -std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-omit-frame-pointer -I$(SOFT3D_DIR) -o soft3d-test-sanitize $(SRC) -lm
	./soft3d-test-sanitize

clean:
	rm -f soft3d-test soft3d-test-sanitize

.PHONY: all test sanitize clean
