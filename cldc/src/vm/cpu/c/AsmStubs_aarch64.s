/*
 * microMIDP: AsmStubs for the C interpreter on an aarch64 *host*.
 *
 * The C interpreter (cpu/c) needs exactly one symbol, end_of_the_world, as a
 * marker at the end of the generated code region. mips, powerpc and sparc each
 * carry a four-line version of this; there was no architecture-neutral choice
 * for the C-interpreter cross targets.
 *
 * The name says aarch64 because the build derives target_arch from `uname -m`
 * on a self-hosted build; the contents deliberately use only generic ELF
 * directives and are also selected by the ARM and Xtensa cross targets.
 * See docs/BACKLOG.md B-28.
 *
 * Licensed GPLv2, as the rest of phoneME -- see /legal/license.txt.
 */
.text
.align 4
    .global end_of_the_world
end_of_the_world:
