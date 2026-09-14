/*
 * I2C for the keypad expander, on the ESP32-S3.
 *
 * The other half of this is javacall/implementation/common/keypad.c, which holds the
 * MCP23017's registers, the debounce and the bit-to-key table and is identical on both
 * machines. This file exists because the Pico SDK and ESP-IDF disagree about everything
 * except the wire.
 *
 * WHY THE PINS WERE A FREE CHOICE HERE AND WERE NOT ON THE RP2350
 *
 * Worth stating, because the RP2350 board file spends thirty lines on the opposite
 * problem and someone reading both will wonder what happened to it.
 *
 * On an RP2350 the I2C clock can only be an odd GPIO -- SCL exists on the n%4 == 1 and 3
 * pins and nowhere else -- and on the MINI-A every free reachable pin was even. A display
 * wire had to move before hardware I2C was possible at all.
 *
 * The ESP32-S3 routes I2C through the GPIO matrix, so any pin will do and the only real
 * constraints are the strapping pins and the ones that are not on a header. Both are
 * already accounted for in the board file. So the pin choice below is about what is left
 * for audio, not about what the peripheral permits.
 *
 * THE NEW DRIVER, NOT THE LEGACY ONE
 *
 * ESP-IDF 5.3 ships both driver/i2c.h and driver/i2c_master.h; the first is deprecated and
 * warns. The new one is also a better fit: i2c_master_transmit_receive() issues the
 * repeated start that the MCP23017 wants between the register address and the read, which
 * the legacy API made the caller assemble by hand -- and which is the one detail of this
 * protocol that is easy to get wrong and hard to see, because a part that gets a STOP
 * there answers with whatever register it was left pointing at.
 */

/* The board header, because this IS a target file -- unlike keypad.c, which must not see
 * it. That distinction is what the RP2350's first attempt got backwards. */
#include "vkvm_pins.h"
#include "vkvm_keypad.h"

#ifdef VKVM_HAS_KEYPAD

#include "driver/i2c_master.h"
#include "vkvm_log.h"

/*
 * 100kHz, matching the RP2350. The part will do 1.7MHz and the wires here are jumpers;
 * the whole keypad is two register reads per VM slice, so the clock is not near anything
 * that matters and the slower edge is worth more than the speed.
 */
#define I2C_HZ          100000
#define I2C_TIMEOUT_MS  100

static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t dev;

int vkvm_i2c_init(void) {
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port                     = -1,     /* -1: let the driver pick a free port */
        .sda_io_num                   = VKVM_PIN_I2C_SDA,
        .scl_io_num                   = VKVM_PIN_I2C_SCL,
        .clk_source                   = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt            = 7,      /* the driver's own default */
        .flags.enable_internal_pullup = true,
    };
    i2c_device_config_t dev_cfg = {
        .dev_addr_length  = I2C_ADDR_BIT_LEN_7,
        .device_address   = VKVM_KEYPAD_ADDR,
        .scl_speed_hz     = I2C_HZ,
    };

    if (i2c_new_master_bus(&bus_cfg, &bus) != ESP_OK) {
        vkvm_log_printf("[vkvm] i2c: bus would not start on SDA %d / SCL %d\n",
                        VKVM_PIN_I2C_SDA, VKVM_PIN_I2C_SCL);
        return -1;
    }
    /*
     * The internal pull-ups are weak -- tens of kilohms -- and are enabled above only so
     * that a bare part with no resistors on it responds at all. A module with its own
     * 4.7k is the arrangement to prefer, and having both is harmless.
     */
    if (i2c_master_bus_add_device(bus, &dev_cfg, &dev) != ESP_OK) {
        vkvm_log_printf("[vkvm] i2c: could not add device 0x%02x\n", VKVM_KEYPAD_ADDR);
        i2c_del_master_bus(bus);
        bus = NULL;
        return -1;
    }
    /*
     * Ask whether anything is actually out there, before the caller starts configuring
     * registers on a part that may not exist.
     *
     * A probe answers a question the register writes cannot: an expander that is absent
     * and one that is present but mis-addressed both make the first write fail, and only
     * this distinguishes "nothing on the bus" from "something, but not at 0x20". The
     * keypad's own idle read then covers the third case -- present, addressed, miswired.
     */
    if (i2c_master_probe(bus, VKVM_KEYPAD_ADDR, I2C_TIMEOUT_MS) != ESP_OK) {
        vkvm_log_printf("[vkvm] i2c: nothing answers at 0x%02x on SDA %d / SCL %d\n",
                        VKVM_KEYPAD_ADDR, VKVM_PIN_I2C_SDA, VKVM_PIN_I2C_SCL);
        /* Not a failure of the bus: the caller reports the absence and carries on with
         * the seven GPIO keys. Returning 0 would have keypad.c write to nothing. */
        return -1;
    }
    return 0;
}

int vkvm_i2c_write_reg(int addr, int reg, int value) {
    unsigned char buf[2];

    (void) addr;                /* fixed at open time by the device handle */
    buf[0] = (unsigned char) reg;
    buf[1] = (unsigned char) value;
    return (dev != NULL &&
            i2c_master_transmit(dev, buf, 2, I2C_TIMEOUT_MS) == ESP_OK) ? 0 : -1;
}

int vkvm_i2c_read_reg(int addr, int reg, unsigned char *out) {
    unsigned char r = (unsigned char) reg;

    (void) addr;
    /* Address then data with a repeated start, no STOP between -- which is what the part
     * expects and what this call exists to produce. */
    return (dev != NULL &&
            i2c_master_transmit_receive(dev, &r, 1, out, 1, I2C_TIMEOUT_MS) == ESP_OK)
           ? 0 : -1;
}

#endif /* VKVM_HAS_KEYPAD */
