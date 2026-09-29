/*
 * On-screen keypad. See keypad.h.
 *
 * The keypad goes BESIDE the canvas, not under it. A J2ME canvas is close to square and the
 * display is wide, so the picture is limited by height and the spare room is horizontal;
 * rows added underneath would come straight out of the application's scale, columns added
 * beside it cost nothing until canvas and keypad together pass the display's aspect.
 *
 * The labels use a small built-in 5x7 font rather than vkvm_font_draw_ascii: that one
 * depends on whichever glyph source was installed and draws nothing when there is none,
 * which would leave the keys unlabelled.
 */

#include "keypad.h"

#include "vkvm_input.h"

#include <string.h>

#define KEYPAD_MIN_W 80

typedef struct {
    const char  *label;         /* NULL is a gap: drawn as background, sends nothing */
    javacall_key key;
} KeyDef;

/*
 *     SK1   SK2
 *          UP
 *     LEFT FIRE RIGHT
 *     CLR  DOWN
 *      1    2    3
 *      4    5    6
 *      7    8    9
 *      *    0    #
 *
 * phoneME's MIDP knows two soft keys. FIRE is separate from 5 because a MIDlet reading raw
 * key codes gets SELECT from one and the digit from the other. Rows carry different numbers
 * of keys and each row is spread across the panel on its own.
 */
static const KeyDef ROW0[] = {{"SK1", JAVACALL_KEY_SOFT1}, {"SK2", JAVACALL_KEY_SOFT2}};
static const KeyDef ROW1[] = {{NULL, 0}, {"UP", JAVACALL_KEY_UP}, {NULL, 0}};
static const KeyDef ROW2[] = {{"LEFT", JAVACALL_KEY_LEFT}, {"FIRE", JAVACALL_KEY_SELECT},
                              {"RIGHT", JAVACALL_KEY_RIGHT}};
static const KeyDef ROW3[] = {{"CLR", JAVACALL_KEY_CLEAR}, {"DOWN", JAVACALL_KEY_DOWN},
                              {NULL, 0}};
static const KeyDef ROW4[] = {{"1", JAVACALL_KEY_1}, {"2", JAVACALL_KEY_2},
                              {"3", JAVACALL_KEY_3}};
static const KeyDef ROW5[] = {{"4", JAVACALL_KEY_4}, {"5", JAVACALL_KEY_5},
                              {"6", JAVACALL_KEY_6}};
static const KeyDef ROW6[] = {{"7", JAVACALL_KEY_7}, {"8", JAVACALL_KEY_8},
                              {"9", JAVACALL_KEY_9}};
static const KeyDef ROW7[] = {{"*", JAVACALL_KEY_ASTERISK}, {"0", JAVACALL_KEY_0},
                              {"#", JAVACALL_KEY_POUND}};

static const struct {
    const KeyDef *keys;
    int           n;
} ROWS[] = {
    {ROW0, 2}, {ROW1, 3}, {ROW2, 3}, {ROW3, 3}, {ROW4, 3}, {ROW5, 3}, {ROW6, 3}, {ROW7, 3},
};
#define ROW_COUNT ((int) (sizeof(ROWS) / sizeof(ROWS[0])))

static int reg_x, reg_y, reg_w, reg_h;
static int held = -1;           /* cell currently pressed, or -1 */
static int drawn = -2;          /* cell highlighted in the last paint; -2 = never painted */

int keypad_width(int canvas_w, int canvas_h, int aspect_w, int aspect_h, int max_w) {
    int w = canvas_h * aspect_w / aspect_h - canvas_w;

    if (w < KEYPAD_MIN_W) {
        w = KEYPAD_MIN_W;
    }
    if (canvas_w + w > max_w) {
        w = max_w - canvas_w;
    }
    return w >= KEYPAD_MIN_W ? w : 0;
}

void keypad_set_region(int x, int y, int w, int h) {
    reg_x = x;
    reg_y = y;
    reg_w = w > 0 ? w : 0;
    reg_h = h;
    held  = -1;
    drawn = -2;
}

int keypad_enabled(void) {
    return reg_w > 0;
}

/* Cells are numbered across rows in order, so one integer identifies any key. */
static int cell_base(int row) {
    int r, base = 0;
    for (r = 0; r < row; r++) {
        base += ROWS[r].n;
    }
    return base;
}

static const KeyDef *cell_key(int cell) {
    int r;
    for (r = 0; r < ROW_COUNT; r++) {
        if (cell < ROWS[r].n) {
            return &ROWS[r].keys[cell];
        }
        cell -= ROWS[r].n;
    }
    return NULL;
}

/* The cell containing this frame pixel, or -1 for outside or a gap. */
static int hit(int x, int y) {
    int row, col, cell;

    if (reg_w <= 0 || x < reg_x || x >= reg_x + reg_w || y < reg_y || y >= reg_y + reg_h) {
        return -1;
    }
    row = (y - reg_y) * ROW_COUNT / reg_h;
    col = (x - reg_x) * ROWS[row].n / reg_w;
    cell = cell_base(row) + col;
    return cell_key(cell)->label != NULL ? cell : -1;
}

static void set_held(int cell) {
    const KeyDef *k;

    if (cell == held) {
        return;
    }
    if (held >= 0 && (k = cell_key(held)) != NULL) {
        vkvm_send_key(k->key, JAVACALL_KEYRELEASED);
    }
    held = cell;
    if (held >= 0 && (k = cell_key(held)) != NULL) {
        vkvm_send_key(k->key, JAVACALL_KEYPRESSED);
    }
}

void keypad_poll(retro_input_state_t input_state, int frame_w, int frame_h) {
    int cell = -1;

    if (reg_w <= 0 || !input_state) {
        set_held(-1);
        return;
    }
    /*
     * One cell at a time: a J2ME keypad is played with one thumb, and tracking several
     * touches would mean tracking several releases for no gain.
     */
    if (input_state(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED)) {
        int px = input_state(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X);
        int py = input_state(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y);

        cell = hit((px + 0x7fff) * frame_w / 0xfffe, (py + 0x7fff) * frame_h / 0xfffe);
    }
    set_held(cell);
}

int keypad_needs_draw(void) {
    return reg_w > 0 && drawn != held;
}

/* ---------------------------------------------------------------------------- drawing */

#define RGB565(r, g, b) ((uint16_t) ((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))

#define GLYPH_W 5
#define GLYPH_H 7

/* 5x7 glyphs, bit 4 of each row is the leftmost pixel. 0-9, A-Z, then space * # */
static const unsigned char FONT[] = {
    0x0E,0x11,0x13,0x15,0x19,0x11,0x0E, 0x04,0x0C,0x04,0x04,0x04,0x04,0x0E,
    0x0E,0x11,0x01,0x02,0x04,0x08,0x1F, 0x1F,0x02,0x04,0x02,0x01,0x11,0x0E,
    0x02,0x06,0x0A,0x12,0x1F,0x02,0x02, 0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E,
    0x06,0x08,0x10,0x1E,0x11,0x11,0x0E, 0x1F,0x01,0x02,0x04,0x08,0x08,0x08,
    0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E, 0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C,
    0x0E,0x11,0x11,0x1F,0x11,0x11,0x11, 0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E,
    0x0E,0x11,0x10,0x10,0x10,0x11,0x0E, 0x1C,0x12,0x11,0x11,0x11,0x12,0x1C,
    0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F, 0x1F,0x10,0x10,0x1E,0x10,0x10,0x10,
    0x0E,0x11,0x10,0x17,0x11,0x11,0x0F, 0x11,0x11,0x11,0x1F,0x11,0x11,0x11,
    0x0E,0x04,0x04,0x04,0x04,0x04,0x0E, 0x07,0x02,0x02,0x02,0x02,0x12,0x0C,
    0x11,0x12,0x14,0x18,0x14,0x12,0x11, 0x10,0x10,0x10,0x10,0x10,0x10,0x1F,
    0x11,0x1B,0x15,0x15,0x11,0x11,0x11, 0x11,0x19,0x15,0x13,0x11,0x11,0x11,
    0x0E,0x11,0x11,0x11,0x11,0x11,0x0E, 0x1E,0x11,0x11,0x1E,0x10,0x10,0x10,
    0x0E,0x11,0x11,0x11,0x15,0x12,0x0D, 0x1E,0x11,0x11,0x1E,0x14,0x12,0x11,
    0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E, 0x1F,0x04,0x04,0x04,0x04,0x04,0x04,
    0x11,0x11,0x11,0x11,0x11,0x11,0x0E, 0x11,0x11,0x11,0x11,0x11,0x0A,0x04,
    0x11,0x11,0x11,0x15,0x15,0x15,0x0A, 0x11,0x11,0x0A,0x04,0x0A,0x11,0x11,
    0x11,0x11,0x0A,0x04,0x04,0x04,0x04, 0x1F,0x01,0x02,0x04,0x08,0x10,0x1F,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x00,0x0A,0x04,0x1F,0x04,0x0A,0x00,
    0x0A,0x1F,0x0A,0x0A,0x0A,0x1F,0x0A,
};

static int glyph_index(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'Z') return 10 + (c - 'A');
    if (c == '*') return 37;
    if (c == '#') return 38;
    return 36;
}

static int text_width(const char *s, int scale) {
    return (int) strlen(s) * (GLYPH_W + 1) * scale;
}

static void fill(uint16_t *frame, int fw, int fh, int x0, int y0, int x1, int y1,
                 uint16_t c) {
    int x, y;
    for (y = y0 < 0 ? 0 : y0; y < y1 && y < fh; y++) {
        for (x = x0 < 0 ? 0 : x0; x < x1 && x < fw; x++) {
            frame[(size_t) y * fw + x] = c;
        }
    }
}

static void put_text(uint16_t *frame, int fw, int fh, int x, int y, const char *s,
                     uint16_t c, int scale) {
    for (; *s; s++, x += (GLYPH_W + 1) * scale) {
        const unsigned char *g = &FONT[glyph_index(*s) * GLYPH_H];
        int row, col;
        for (row = 0; row < GLYPH_H; row++) {
            for (col = 0; col < GLYPH_W; col++) {
                if (g[row] & (1u << (GLYPH_W - 1 - col))) {
                    fill(frame, fw, fh, x + col * scale, y + row * scale,
                         x + (col + 1) * scale, y + (row + 1) * scale, c);
                }
            }
        }
    }
}

void keypad_draw(uint16_t *frame, int fw, int fh) {
    const uint16_t gap_bg  = RGB565(0x16, 0x18, 0x1E);
    const uint16_t key_bg  = RGB565(0x28, 0x24, 0x30);
    const uint16_t key_dn  = RGB565(0x60, 0x50, 0x70);
    const uint16_t edge    = RGB565(0x10, 0x10, 0x18);
    const uint16_t label   = RGB565(0xD0, 0xD0, 0xD0);
    int row, col;

    drawn = held;
    if (reg_w <= 0) {
        return;
    }
    for (row = 0; row < ROW_COUNT; row++) {
        int cols = ROWS[row].n;
        int y0 = reg_y + row * reg_h / ROW_COUNT;
        int y1 = reg_y + (row + 1) * reg_h / ROW_COUNT;
        int base = cell_base(row);
        int widest = 1;
        int scale;

        /* One size for the whole row, set by its widest label: sizing each key on its own
         * left RIGHT visibly smaller than LEFT beside it. */
        for (col = 0; col < cols; col++) {
            const char *l = ROWS[row].keys[col].label;
            if (l && text_width(l, 1) > widest) {
                widest = text_width(l, 1);
            }
        }
        scale = (reg_w / cols) / (widest + 8);
        if (scale > (y1 - y0) / (GLYPH_H + 6)) {
            scale = (y1 - y0) / (GLYPH_H + 6);
        }
        if (scale < 1) {
            scale = 1;
        }
        if (scale > 4) {
            scale = 4;
        }

        for (col = 0; col < cols; col++) {
            const KeyDef *k = &ROWS[row].keys[col];
            int x0 = reg_x + col * reg_w / cols;
            int x1 = reg_x + (col + 1) * reg_w / cols;
            uint16_t bg = !k->label ? gap_bg : ((base + col) == held ? key_dn : key_bg);

            fill(frame, fw, fh, x0, y0, x1, y1, bg);
            /* One-pixel gap on the right and bottom, so the keys read as keys. */
            fill(frame, fw, fh, x1 - 1, y0, x1, y1, edge);
            fill(frame, fw, fh, x0, y1 - 1, x1, y1, edge);
            if (k->label) {
                put_text(frame, fw, fh, x0 + ((x1 - x0) - text_width(k->label, scale)) / 2,
                         y0 + ((y1 - y0) - GLYPH_H * scale) / 2, k->label, label, scale);
            }
        }
    }
}
