/*
 * The built-in sink: a Linux framebuffer.
 *
 * This is not the shipping output path -- the libretro core installs its own sink and
 * never comes here. It exists so that the port can be run and LOOKED AT on this machine,
 * without a frontend and without hardware, which is the whole reason the port is being
 * built for armhf-on-desktop before it is built for the Vita.
 *
 * Two things it has to get right, both learned from patching phoneME's own fb_port:
 *
 *   depth        MIDP always renders RGB565; the framebuffer is usually 32bpp. The
 *                conversion belongs here, at the handover, and nowhere else.
 *
 *   expansion    Expanding 5 bits to 8 by shifting left leaves the maximum at 0xF8, so
 *                white comes out grey and every bright colour is slightly dark. The low
 *                bits have to be filled by repeating the high ones.
 *
 * It also centres, because a MIDP screen is small and a desktop framebuffer is not, and
 * a picture in the corner is harder to judge than one in the middle.
 */

#include "vkvm_video.h"

/*
 * Desktop only.
 *
 * A Vita has no framebuffer device and no <sys/mman.h> -- VitaSDK ships neither -- and it
 * does not need one: the libretro core installs its own sink and this default is never
 * reached. Rather than exclude the file from that build and have the symbol vanish, the
 * whole implementation is compiled out and vkvm_fb_present stays defined as a no-op, so
 * lcd.c's "fall back to the built-in sink" needs no target-specific branch of its own.
 */
/*
 * __vita__ used to be in this condition. It said the same thing as the flag beside it and
 * put the name of one machine in the layer that is meant to have none, so it was replaced
 * by the flag -- but the flag was added to targets/libretro/Makefile, which does not
 * compile this file. It compiles the core's own sources and links a javacall library built
 * elsewhere. So nothing defined the flag where it was read, and the Vita build failed here
 * on <linux/fb.h> until javacall/configuration/vita/environment.gmk set it (#77).
 *
 * The lesson is about this directory rather than about the Vita: implementation/common is
 * compiled by the javacall build of every target, so a flag that guards a file here has to
 * be set by a javacall CONFIGURATION. A frontend's own Makefile cannot reach it, however
 * much the define looks like it belongs there.
 */
#if defined(VKVM_NO_FRAMEBUFFER)

void vkvm_fb_present(const javacall_pixel *pixels, int width, int height,
                     int yStart, int yEnd, void *user) {
    (void) pixels; (void) width; (void) height;
    (void) yStart; (void) yEnd; (void) user;
}

#else

#include <fcntl.h>
#include <linux/fb.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static int             fb_fd = -1;
static unsigned char  *fb_mem;
static size_t          fb_size;
static int             fb_width, fb_height, fb_depth, fb_stride;
static int             fb_tried;

static void fb_open(void) {
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    const char *dev;

    fb_tried = 1;

    dev = getenv("VKVM_FB_DEVICE");
    if (dev == NULL) {
        dev = "/dev/fb0";
    }

    fb_fd = open(dev, O_RDWR);
    if (fb_fd < 0) {
        return;
    }
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &var) != 0 ||
        ioctl(fb_fd, FBIOGET_FSCREENINFO, &fix) != 0) {
        close(fb_fd);
        fb_fd = -1;
        return;
    }

    fb_width  = var.xres;
    fb_height = var.yres;
    fb_depth  = var.bits_per_pixel;
    fb_stride = fix.line_length;
    fb_size   = (size_t) fb_stride * (size_t) fb_height;

    if (fb_depth != 16 && fb_depth != 32) {
        close(fb_fd);
        fb_fd = -1;
        return;
    }

    fb_mem = (unsigned char *) mmap(NULL, fb_size, PROT_READ | PROT_WRITE,
                                    MAP_SHARED, fb_fd, 0);
    if (fb_mem == MAP_FAILED) {
        fb_mem = NULL;
        close(fb_fd);
        fb_fd = -1;
    }
}

/*
 * RGB565 -> XRGB8888, one row.
 *
 * The low bits are filled by repeating the high ones, so 5-bit 0x1F becomes 0xFF rather
 * than 0xF8. Without that, white is visibly grey -- which is exactly how this was noticed
 * in the first place.
 */
static void expand_row(unsigned int *dst, const javacall_pixel *src, int n) {
    int i;

    for (i = 0; i < n; i++) {
        unsigned int p = src[i];
        unsigned int r = (p >> 11) & 0x1F;
        unsigned int g = (p >> 5)  & 0x3F;
        unsigned int b =  p        & 0x1F;

        r = (r << 3) | (r >> 2);
        g = (g << 2) | (g >> 4);
        b = (b << 3) | (b >> 2);
        dst[i] = (r << 16) | (g << 8) | b;
    }
}

void vkvm_fb_present(const javacall_pixel *pixels, int width, int height,
                     int yStart, int yEnd, void *user) {
    int offX, offY, y, copyW;

    (void) user;

    if (!fb_tried) {
        fb_open();
    }
    if (fb_mem == NULL || pixels == NULL) {
        return;
    }

    /* Centre, and never off the top or left even if the framebuffer is the smaller one. */
    offX = (fb_width  - width)  / 2;
    offY = (fb_height - height) / 2;
    if (offX < 0) {
        offX = 0;
    }
    if (offY < 0) {
        offY = 0;
    }

    copyW = width;
    if (offX + copyW > fb_width) {
        copyW = fb_width - offX;
    }
    if (copyW <= 0) {
        return;
    }

    for (y = yStart; y <= yEnd; y++) {
        int fy = offY + y;
        unsigned char *row;

        if (fy < 0 || fy >= fb_height) {
            continue;
        }
        row = fb_mem + (size_t) fy * (size_t) fb_stride;

        if (fb_depth == 32) {
            expand_row((unsigned int *) row + offX, pixels + (size_t) y * width, copyW);
        } else {
            memcpy((javacall_pixel *) row + offX,
                   pixels + (size_t) y * width,
                   (size_t) copyW * sizeof(javacall_pixel));
        }
    }
}

#endif /* framebuffer */
