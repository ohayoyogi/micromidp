/*
 * KDDI profile (KDDIP): native side of com.kddi.system.PhoneSystem.
 * Part of micromidp, GPL-2.0-only.
 */
#include <kni.h>

#include "vkvm_input.h"

KNIEXPORT KNI_RETURNTYPE_INT
KNIDECL(com_kddi_system_PhoneSystem_keyBits) {
    KNI_ReturnInt((jint) vkvm_key_bits());
}
