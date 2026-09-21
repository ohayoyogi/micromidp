/*
 * VKVM_WEAK -- a default a target may replace, where the linker supports it.
 *
 * Several defaults in this directory are weak so that a target can supply its own without
 * a build-time switch: the Vita's font_scepvf.c replaces all three font entry points just
 * by being linked in, and the MCU targets replace the heap pool and the I2C stubs the
 * same way.
 *
 * WHY WINDOWS DOES NOT GET ONE
 *
 * A weak definition inside a static archive does not satisfy an undefined reference in
 * PE/COFF. The member is simply never extracted, so a Windows link fails on
 * vkvm_font_metrics while libjavacall.a holds a perfectly good copy -- the symbol is both
 * `w` (weak defined) and `U` (undefined) in the same archive.
 *
 * Nothing overrides these on Windows: the only overriders are the Vita and the MCU
 * targets. So there the definitions are ordinary and strong. If a Windows target ever
 * wants to replace one, it will get a duplicate-symbol error naming the function, which
 * is a better failure than the silent one this avoids.
 */

#ifndef VKVM_WEAK_H
#define VKVM_WEAK_H

#if defined(_WIN32)
#define VKVM_WEAK
#else
#define VKVM_WEAK __attribute__((weak))
#endif

#endif /* VKVM_WEAK_H */
