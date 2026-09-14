/*
 * The screen.
 *
 * Twenty entry points, but only three ideas:
 *
 *   javacall_lcd_get_screen        hand MIDP a buffer to draw into
 *   javacall_lcd_flush*            that buffer is now worth showing
 *   javacall_lcd_get_screen_*      how big is it
 *
 * The rest answer questions about a device that has one fixed, built-in, non-rotating
 * screen, and exist because the interface also has to describe phones with two.
 *
 * The buffer is javacall_pixel, which is `unsigned short` -- RGB565 -- in every
 * configuration. MIDP's renderer draws nothing else, and jcapp_init refuses to start if
 * javacall_lcd_get_screen reports any other encoding. That means a target whose display
 * is not 16bpp does NOT need a different renderer; it needs a conversion in the one place
 * the frame is handed over. See vkvm_video.h.
 *
 * Ownership: this file allocates the buffer and keeps it until finalize. MIDP holds the
 * pointer across the whole run, so it must not move -- no realloc on a size change, which
 * is also why the size is fixed at init.
 */

#include <javacall_lcd.h>

#include "vkvm_log.h"
#include "vkvm_video.h"

#include <stdlib.h>

/* The size the skin resources in this build are drawn for, and what the fb configuration
 * uses. An unconfigured run therefore looks like the known-good one. */
#define VKVM_DEFAULT_SCREEN_WIDTH  176
#define VKVM_DEFAULT_SCREEN_HEIGHT 210

/*
 * One display, id 0.
 *
 * The interface is written for devices with a main screen and a lid screen, so almost
 * every function takes a hardwareId. There is exactly one here, and saying so once is
 * better than threading an argument that is always the same value.
 */
#define VKVM_DISPLAY_ID 0

static javacall_pixel *screen;
static int             screen_width  = VKVM_DEFAULT_SCREEN_WIDTH;
static int             screen_height = VKVM_DEFAULT_SCREEN_HEIGHT;
static javacall_bool   full_screen_mode;

static vkvm_present_fn present_fn;
static void           *present_user;

void vkvm_set_present(vkvm_present_fn fn, void *user) {
    present_fn   = fn;
    present_user = user;
}

void vkvm_set_screen_size(int width, int height) {
    /* Ignored once the buffer exists: MIDP is holding the pointer and has already been
     * told the geometry. Silently resizing here would hand it a buffer of a different
     * shape than the one it computes offsets against. */
    if (screen != NULL || width <= 0 || height <= 0) {
        return;
    }
    screen_width  = width;
    screen_height = height;
}

javacall_result javacall_lcd_init(void) {
    if (screen != NULL) {
        return JAVACALL_OK;
    }
    screen = (javacall_pixel *) calloc((size_t) (screen_width * screen_height),
                                       sizeof(javacall_pixel));
    /*
     * Reported, because failing here is invisible everywhere else.
     *
     * MIDP cannot create a display without this buffer, and a MIDlet cannot start without
     * a display -- so the symptom is that every MIDlet fails identically, at a place that
     * says nothing about frame buffers. On a device with half a megabyte of RAM this is
     * not a hypothetical: 176x220 is 77KB, taken after the VM's pool has already been
     * handed most of what there is.
     */
    vkvm_log_printf("[vkvm] lcd %dx%d = %d bytes: %s\n",
                    screen_width, screen_height,
                    screen_width * screen_height * (int) sizeof(javacall_pixel),
                    (screen == NULL) ? "REFUSED" : "ok");
    if (screen == NULL) {
        return JAVACALL_FAIL;
    }
    if (present_fn == NULL) {
        present_fn = vkvm_fb_present;
    }
    return JAVACALL_OK;
}

javacall_result javacall_lcd_finalize(void) {
    free(screen);
    screen = NULL;
    return JAVACALL_OK;
}

javacall_pixel *javacall_lcd_get_screen(int hardwareId, int *screenWidth,
                                        int *screenHeight,
                                        javacall_lcd_color_encoding_type *colorEncoding) {
    (void) hardwareId;

    if (screen == NULL) {
        return NULL;
    }
    if (screenWidth != NULL) {
        *screenWidth = screen_width;
    }
    if (screenHeight != NULL) {
        *screenHeight = screen_height;
    }
    if (colorEncoding != NULL) {
        /* Not a preference. MIDP terminates on anything else; see the file comment. */
        *colorEncoding = JAVACALL_LCD_COLOR_RGB565;
    }
    return screen;
}

javacall_result javacall_lcd_flush(int hardwareId) {
    (void) hardwareId;

    if (screen == NULL || present_fn == NULL) {
        return JAVACALL_FAIL;
    }
    present_fn(screen, screen_width, screen_height, 0, screen_height - 1, present_user);
    return JAVACALL_OK;
}

javacall_result javacall_lcd_flush_partial(int hardwareId, int ystart, int yend) {
    (void) hardwareId;

    if (screen == NULL || present_fn == NULL) {
        return JAVACALL_FAIL;
    }
    /*
     * Clamped rather than trusted. MIDP computes these from the dirty region and they
     * have been observed elsewhere in this stack to arrive one past the end; a sink that
     * takes them at face value reads off the end of the buffer for a repaint that touched
     * the bottom row.
     */
    if (ystart < 0) {
        ystart = 0;
    }
    if (yend >= screen_height) {
        yend = screen_height - 1;
    }
    if (ystart > yend) {
        return JAVACALL_OK;
    }
    present_fn(screen, screen_width, screen_height, ystart, yend, present_user);
    return JAVACALL_OK;
}

int javacall_lcd_get_screen_width(int hardwareId) {
    (void) hardwareId;
    return screen_width;
}

int javacall_lcd_get_screen_height(int hardwareId) {
    (void) hardwareId;
    return screen_height;
}

/* ------------------------------------------------------ full screen and orientation */

javacall_result javacall_lcd_set_full_screen_mode(int hardwareId,
                                                  javacall_bool useFullScreen) {
    (void) hardwareId;
    /*
     * Recorded, not acted on.
     *
     * Full-screen mode is MIDP's own decision about how much of the buffer the MIDlet
     * gets -- with the soft-button bar or without it. MIDP does that arithmetic itself
     * against the geometry this file reports; the buffer does not change size and the
     * platform has nothing to do. Answering the query correctly still matters, because
     * MIDP asks.
     */
    full_screen_mode = useFullScreen;
    return JAVACALL_OK;
}

javacall_bool javacall_lcd_get_full_screen_mode(int hardwareId) {
    (void) hardwareId;
    return full_screen_mode;
}

javacall_bool javacall_lcd_reverse_orientation(int hardwareId) {
    (void) hardwareId;
    /*
     * Refused, and the return value says so: it reports the orientation AFTER the call.
     *
     * Rotating means swapping width and height, which means a different buffer -- and
     * MIDP is holding a pointer to this one. Supporting it is a real piece of work
     * (the fb port needs a whole second blit path for it), not a flag, and nothing in
     * this project needs it yet.
     */
    return JAVACALL_FALSE;
}

javacall_bool javacall_lcd_get_reverse_orientation(int hardwareId) {
    (void) hardwareId;
    return JAVACALL_FALSE;
}

void javacall_lcd_handle_clamshell() {
    /* No lid. */
}

/* ------------------------------------------------------------------- soft buttons */

javacall_bool javacall_lcd_is_native_softbutton_layer_supported(void) {
    /*
     * No.
     *
     * Saying yes means the platform draws the soft-key labels itself, in its own bar
     * outside the MIDP buffer. Saying no leaves MIDP's chameleon skin to draw them, which
     * is what the skin resources in this build are for, and keeps the whole screen in one
     * buffer -- which is what makes a single flush enough.
     */
    return JAVACALL_FALSE;
}

javacall_result javacall_lcd_set_native_softbutton_label(const javacall_utf16 *label,
                                                         int len, int index) {
    (void) label;
    (void) len;
    (void) index;
    /* Never called while the layer is unsupported, but the symbol has to exist. */
    return JAVACALL_NOT_IMPLEMENTED;
}

/* ------------------------------------------------------------ describing the display */

int javacall_lcd_get_current_hardwareId() {
    return VKVM_DISPLAY_ID;
}

char *javacall_lcd_get_display_name(int hardwareId) {
    (void) hardwareId;
    /* Shown in MIDP's display-selection UI, which is only reachable with more than one
     * display. Named anyway so a log line has something to print. */
    return (char *) "primary";
}

javacall_bool javacall_lcd_is_display_primary(int hardwareId) {
    (void) hardwareId;
    return JAVACALL_TRUE;
}

javacall_bool javacall_lcd_is_display_buildin(int hardwareId) {
    (void) hardwareId;
    return JAVACALL_TRUE;
}

javacall_bool javacall_lcd_is_display_pen_supported(int hardwareId) {
    (void) hardwareId;
    /*
     * Yes. The Vita has a touchscreen, and the libretro core already synthesises pointer
     * events from it (VITAKVM_TOUCH in the test frontend). Reporting no here makes MIDP
     * drop javanotify_pen_event on the floor, which would look like the touchscreen not
     * working rather than like a capability that was declared away.
     */
    return JAVACALL_TRUE;
}

javacall_bool javacall_lcd_is_display_pen_motion_supported(int hardwareId) {
    (void) hardwareId;
    return JAVACALL_TRUE;
}

int javacall_lcd_get_display_capabilities(int hardwareId) {
    /*
     * Everything except a file selector.
     *
     * This used to return 0, and 0 is not "no opinion" -- MIDP reads it as "just a Canvas
     * is supported", which makes Form, List, TextBox and even a screen title illegal. The
     * application manager is a Form with a title, so it threw
     * IllegalArgumentException: This display does not support title
     * before drawing anything, and every other MIDlet built out of high-level widgets
     * would have hit the same wall. Canvas MIDlets -- the ones this port was tested with,
     * and most games -- never ask, which is why it took a Form to find it.
     *
     * The bits are DisplayDevice's: input events, commands, forms, ticker, title, alerts,
     * lists, text boxes, tabbed panes. FILESELECTORS (512) is left off because there is no
     * file selector here; claiming it would offer the user a browser that cannot open.
     */
    (void) hardwareId;
    return 1 | 2 | 4 | 8 | 16 | 32 | 64 | 128 | 256;
}

int *javacall_lcd_get_display_device_ids(int *n) {
    /*
     * A static array, not an allocation: MIDP keeps the pointer and never frees it.
     * Returning malloc'd memory here leaks once per query, and MIDP queries on every
     * display enumeration.
     */
    static int ids[1] = { VKVM_DISPLAY_ID };

    if (n != NULL) {
        *n = 1;
    }
    return ids;
}
