/*
 * I2C for the keypad expander, on the RP2350.
 *
 * WHY SCL IS ON GP21 AND THE DISPLAY MOVED TO MAKE ROOM
 *
 * Only the odd positions of this board's headers are on a 2.54mm pitch, and the pins that
 * left reachable are all even -- GP12, 28, 30, 32, 34, 40, 42. An RP2350's I2C clock can
 * only be an odd GPIO (SCL is the n%4 == 1 or 3 pin), so not one of the free pins could
 * carry it. Checked against io_bank0.h rather than assumed, after being wrong once about
 * which SPI functions live where.
 *
 * The odd pins that ARE reachable -- GP21, GP23, GP25 -- were all taken by the display.
 * GP23 is the only reachable SPI0 TX, so MOSI cannot move; GP25 is chip select. GP21 held
 * the data/command line, which is an ordinary output that can be anywhere, so it went to
 * GP12 and GP21 became the clock. One display wire moved and hardware I2C became possible;
 * the alternative was bit-banging or spending a PIO state machine.
 */

/* The board header, because this IS a target file -- unlike keypad.c, which must not see
 * it. That distinction is what the first attempt got backwards. */
#include "vkvm_pins.h"
#include "vkvm_keypad.h"

#ifdef VKVM_HAS_KEYPAD

#include "hardware/i2c.h"
#include "hardware/gpio.h"

int vkvm_i2c_init(void) {
    i2c_init(VKVM_I2C_INST, 100 * 1000);
    gpio_set_function(VKVM_PIN_I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(VKVM_PIN_I2C_SCL, GPIO_FUNC_I2C);
    /* The expander board may carry its own; these cost nothing and make a bare part work. */
    gpio_pull_up(VKVM_PIN_I2C_SDA);
    gpio_pull_up(VKVM_PIN_I2C_SCL);
    return 0;
}

int vkvm_i2c_write_reg(int addr, int reg, int value) {
    unsigned char buf[2];

    buf[0] = (unsigned char) reg;
    buf[1] = (unsigned char) value;
    return (i2c_write_blocking(VKVM_I2C_INST, (uint8_t) addr, buf, 2, false) == 2) ? 0 : -1;
}

int vkvm_i2c_read_reg(int addr, int reg, unsigned char *out) {
    unsigned char r = (unsigned char) reg;

    /* No stop between the address write and the read, which is what the part expects. */
    if (i2c_write_blocking(VKVM_I2C_INST, (uint8_t) addr, &r, 1, true) != 1) {
        return -1;
    }
    return (i2c_read_blocking(VKVM_I2C_INST, (uint8_t) addr, out, 1, false) == 1) ? 0 : -1;
}

#endif
