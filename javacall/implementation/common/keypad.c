/*
 * The twelve keys a phone had and a game console does not: 0-9, star and hash.
 *
 * WHY THEY ARE NOT ON GPIO LIKE THE OTHER SEVEN
 *
 * Twelve more pins is twelve pins neither board has. On the RP2350B-MINI-A only the odd
 * positions of the headers sit on a 2.54mm pitch, which leaves seven usable pins in total;
 * on the ESP32-S3-Nano the display and the existing keys leave the same seven. A 4x3 matrix
 * would fit in exactly those seven and leave nothing for the I2S audio that docs/AUDIO.md
 * is waiting to place.
 *
 * An I2C expander costs two, and every board file in this tree says why a matrix was
 * avoided elsewhere: without diodes it reports a fourth key nobody pressed when three are
 * held. That reasoning does not apply to a keypad -- nobody holds three digits -- but not
 * needing the argument at all is better than winning it, and the expander makes the
 * question disappear rather than answering it.
 *
 * MCP23017 rather than the 8-bit parts: sixteen inputs take all twelve keys DIRECTLY, one
 * per pin, so there is no scanning, no ghosting and no matrix. It also has internal
 * pull-ups, which means the switches are wired exactly like the seven already there --
 * one side to the key, the other to ground.
 *
 * WHAT THIS FILE DOES NOT KNOW
 *
 * How to talk to an I2C bus. That is two functions the target supplies, because the Pico
 * SDK and ESP-IDF disagree about everything except the wire. Everything above the wire --
 * the register numbers, the configuration, the debounce, which bit is which key -- is here
 * and is identical on both machines.
 */

#include "vkvm_keypad.h"
#include "vkvm_input.h"
#include "vkvm_log.h"

/*
 * No bus, unless a target says otherwise. Weak, so that the boards which have no expander
 * link without knowing this file exists, and the one that does simply defines these.
 */
__attribute__((weak)) int vkvm_i2c_init(void) { return -1; }
__attribute__((weak)) int vkvm_i2c_write_reg(int a, int r, int v) {
    (void) a; (void) r; (void) v; return -1;
}
__attribute__((weak)) int vkvm_i2c_read_reg(int a, int r, unsigned char *o) {
    (void) a; (void) r; (void) o; return -1;
}

/* MCP23017, bank 0 (the power-on default), which is why these are the even/odd pairs. */
#define REG_IODIRA  0x00        /* 1 = input */
#define REG_IODIRB  0x01
#define REG_GPPUA   0x0C        /* 1 = 100k pull-up */
#define REG_GPPUB   0x0D
#define REG_GPIOA   0x12
#define REG_GPIOB   0x13

/*
 * Bit to key.
 *
 * Port A carries 0-7, port B carries 8, 9, star and hash, so the wiring runs in order
 * around the part and the table below is the whole of the mapping. A board that wires it
 * differently changes this array and nothing else.
 *
 * The digits go as their character codes, which is what javacall_keypress.h defines them
 * as -- JAVACALL_KEY_0 is '0'. phoneME's key map turns 1/3/7/9 into GAME_A..GAME_D and
 * leaves the rest as ordinary key codes, which is what a text field or a calculator wants.
 * The five directions stay on GPIO precisely because they must NOT arrive as digits: that
 * was measured, and an application manager that ignored every key was how it showed.
 */
static const javacall_key keypad_map[16] = {
    JAVACALL_KEY_0, JAVACALL_KEY_1, JAVACALL_KEY_2, JAVACALL_KEY_3,
    JAVACALL_KEY_4, JAVACALL_KEY_5, JAVACALL_KEY_6, JAVACALL_KEY_7,
    JAVACALL_KEY_8, JAVACALL_KEY_9, JAVACALL_KEY_ASTERISK, JAVACALL_KEY_POUND,
    0, 0, 0, 0                  /* four spare inputs, tied high, never reported */
};

/* Four consecutive agreeing samples, as on the GPIO keys. At one poll per VM slice that is
 * a few milliseconds: too short to lose a tap, too long for a switch's bounce to fake a
 * second press. */
#define DEBOUNCE_SAMPLES 4

static unsigned short pressed;          /* debounced state last delivered to MIDP */
static unsigned short last_sample;
static unsigned char  run[16];
static int            ready;
static int            addr;

int vkvm_keypad_init(int i2c_address) {
    addr = i2c_address;

    if (vkvm_i2c_init() != 0) {
        vkvm_log_printf("[vkvm] keypad: no I2C; the twelve keys are absent\n");
        return -1;
    }
    /*
     * Inputs with pull-ups on both ports. Written before anything is read, because the
     * part powers up with the pull-ups off and every key would then read as pressed --
     * a floating input is not a released one.
     */
    if (vkvm_i2c_write_reg(addr, REG_IODIRA, 0xFF) != 0 ||
        vkvm_i2c_write_reg(addr, REG_IODIRB, 0xFF) != 0 ||
        vkvm_i2c_write_reg(addr, REG_GPPUA,  0xFF) != 0 ||
        vkvm_i2c_write_reg(addr, REG_GPPUB,  0xFF) != 0) {
        vkvm_log_printf("[vkvm] keypad: MCP23017 at 0x%02x did not answer\n",
                        addr);
        return -1;
    }
    ready       = 1;
    pressed     = 0;
    last_sample = 0;
    vkvm_log_printf("[vkvm] keypad: 12 keys on an MCP23017 at 0x%02x\n", addr);

    /*
     * What the pins read before anybody has touched anything.
     *
     * On a keypad that has never been wired, the likely faults are a switch to the wrong
     * rail, a short, or a pin left floating -- and every one of them shows here, as a key
     * that is already down. Waiting to discover that by pressing keys means confusing it
     * with "the key I pressed did nothing", which is a different problem with a different
     * fix.
     *
     * A correct board reads 0xFFFF: pulled up, nothing pressed.
     */
    {
        unsigned char a = 0, b = 0;

        if (vkvm_i2c_read_reg(addr, REG_GPIOA, &a) == 0 &&
            vkvm_i2c_read_reg(addr, REG_GPIOB, &b) == 0) {
            unsigned short raw = (unsigned short) (a | (b << 8));

            vkvm_log_printf("[vkvm] keypad: idle reads 0x%04x %s\n", raw,
                            (raw == 0xFFFF) ? "(all released, as expected)"
                                            : "<-- SOME KEY ALREADY READS PRESSED");
        }
    }
    return 0;
}

void vkvm_keypad_poll(void) {
    unsigned char  a = 0, b = 0;
    unsigned short raw, sample;
    int            i;

    if (!ready) {
        return;
    }
    if (vkvm_i2c_read_reg(addr, REG_GPIOA, &a) != 0 ||
        vkvm_i2c_read_reg(addr, REG_GPIOB, &b) != 0) {
        return;                 /* a dropped read is a frame, not a state */
    }
    raw = (unsigned short) (a | (b << 8));
    /* Pulled up and switched to ground, so a low bit is a pressed key. */
    sample = (unsigned short) ~raw;

    for (i = 0; i < 16; i++) {
        unsigned short m = (unsigned short) (1u << i);
        int now = (sample & m) != 0;

        if (keypad_map[i] == 0) {
            continue;
        }
        if (now == ((pressed & m) != 0)) {
            run[i] = 0;
        } else {
            run[i] = (now == ((last_sample & m) != 0)) ? (unsigned char) (run[i] + 1) : 1;
            if (run[i] >= DEBOUNCE_SAMPLES) {
                pressed = (unsigned short) (now ? (pressed | m) : (pressed & ~m));
                /*
                 * Named the way the part's own pins are named, GPA0..GPB7, so a wire on
                 * the wrong pin reads as itself: press 7 and read EXPA3, and the schematic
                 * says where to look. The GPIO keys print their pin number for the same
                 * reason -- this is the same line in the same shape.
                 */
                vkvm_log_printf("[vkvm] key EXP%c%d %c %s\n",
                                (i < 8) ? 'A' : 'B', i & 7,
                                (char) keypad_map[i], now ? "down" : "up");
                vkvm_send_key(keypad_map[i],
                              now ? JAVACALL_KEYPRESSED : JAVACALL_KEYRELEASED);
                run[i] = 0;
            }
        }
    }
    last_sample = sample;
}
