/* Opt-in, bounded Windows test control.  Disabled unless MICROMIDP_TEST_DIR is set. */
#ifndef MICROMIDP_TEST_INTERFACE_H
#define MICROMIDP_TEST_INTERFACE_H

#include "javacall_defs.h"

void midp_test_interface_init(void);
int midp_test_interface_is_enabled(void);
void midp_test_interface_poll(void);
void midp_test_interface_frame(const javacall_pixel* pixels, int width, int height);
void midp_test_interface_close(void);

#endif
