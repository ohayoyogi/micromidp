# Host-only regression tests for the shared 3D rasteriser (docs/SOFT3D.md).
KDDIP_NATIVE = ../../profiles/kddi/src/cldc_application/native
SOFT3D_DIR = ../../javacall/implementation/soft3d
CFLAGS   ?= -std=c99 -O2 -Wall -Wextra -Wdouble-promotion -Werror -I$(SOFT3D_DIR)
SRC       = soft3d-test.c $(SOFT3D_DIR)/soft3d.c
M3D_SRC   = $(SOFT3D_DIR)/micro3d.c $(SOFT3D_DIR)/soft3d.c
LINE_SRC  = kddip-line-test.c $(SOFT3D_DIR)/soft3d.c
LINE_HDR  = $(KDDIP_NATIVE)/kddip_m3d_line.h $(SOFT3D_DIR)/vkvm_soft3d.h

M3G_SRC   = $(SOFT3D_DIR)/m3g.c $(SOFT3D_DIR)/m3g_render.c $(SOFT3D_DIR)/inflate.c \
            $(M3D_SRC)
M3G_HDR   = $(SOFT3D_DIR)/vkvm_m3g.h $(SOFT3D_DIR)/vkvm_inflate.h $(SOFT3D_DIR)/vkvm_micro3d.h \
            $(SOFT3D_DIR)/vkvm_soft3d.h

all: soft3d-test micro3d-test m3dview m3g-test kddip-line-test

micro3d-test: micro3d-test.c $(M3D_SRC) $(SOFT3D_DIR)/vkvm_micro3d.h $(SOFT3D_DIR)/vkvm_soft3d.h
	$(CC) $(CFLAGS) -o $@ micro3d-test.c $(M3D_SRC) -lm

m3dview: m3dview.c $(M3D_SRC) $(SOFT3D_DIR)/vkvm_micro3d.h $(SOFT3D_DIR)/vkvm_soft3d.h
	$(CC) $(CFLAGS) -o $@ m3dview.c $(M3D_SRC) -lm

m3g-test: m3g-test.c zlib-vectors.h $(M3G_SRC) $(M3G_HDR)
	$(CC) $(CFLAGS) -o $@ m3g-test.c $(M3G_SRC) -lm

soft3d-test: $(SRC) $(SOFT3D_DIR)/vkvm_soft3d.h
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm

kddip-line-test: $(LINE_SRC) $(LINE_HDR)
	$(CC) $(CFLAGS) -I$(KDDIP_NATIVE) -o $@ $(LINE_SRC) -lm

kddip-line-test-sanitize: $(LINE_SRC) $(LINE_HDR)
	$(CC) -std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-omit-frame-pointer -I$(SOFT3D_DIR) -I$(KDDIP_NATIVE) -o $@ $(LINE_SRC) -lm

test: soft3d-test micro3d-test m3g-test kddip-line-test
	./soft3d-test
	./micro3d-test
	./m3g-test
	./kddip-line-test

sanitize: $(SRC) $(SOFT3D_DIR)/vkvm_soft3d.h kddip-line-test-sanitize
	$(CC) -std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-omit-frame-pointer -I$(SOFT3D_DIR) -o soft3d-test-sanitize $(SRC) -lm
	./soft3d-test-sanitize
	$(CC) -std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-omit-frame-pointer -I$(SOFT3D_DIR) -o micro3d-test-sanitize \
	    micro3d-test.c $(M3D_SRC) -lm
	./micro3d-test-sanitize
	$(CC) -std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	    -fno-omit-frame-pointer -I$(SOFT3D_DIR) -o m3g-test-sanitize \
	    m3g-test.c $(M3G_SRC) -lm
	./m3g-test-sanitize
	./kddip-line-test-sanitize

clean:
	rm -f soft3d-test soft3d-test-sanitize micro3d-test micro3d-test-sanitize m3dview \
	    m3g-test m3g-test-sanitize kddip-line-test kddip-line-test-sanitize

.PHONY: all test sanitize clean
