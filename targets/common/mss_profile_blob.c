/*
 * Embeds a micro-smaf-synth profile block (a "MSPF" file) in the firmware, so that the voice data
 * of a build is a file that can be replaced: build with VKVM_MSS_PROFILE=<file.mspf> and the
 * block is linked into the read-only data. synth_mss.c finds it through the two symbols below and
 * installs it when it creates the synthesiser; without this file in the build, the engine's own
 * profile is used.
 *
 * The block is read in place (the engine does not copy it), so it must be aligned and must stay
 * in memory that the synthesiser can read at any time: flash on RP2350 and ESP32-S3 (XIP).
 * VKVM_MSS_PROFILE_PATH is the absolute path of the file as a string literal.
 */

#ifndef VKVM_MSS_PROFILE_PATH
#error "VKVM_MSS_PROFILE_PATH must name the profile block to embed (build option VKVM_MSS_PROFILE)"
#endif

__asm__(
    ".pushsection .rodata.vkvm_mss_profile,\"a\"\n"
    ".balign 8\n"
    ".global vkvm_mss_profile_blob\n"
    "vkvm_mss_profile_blob:\n"
    ".incbin \"" VKVM_MSS_PROFILE_PATH "\"\n"
    "vkvm_mss_profile_blob_end:\n"
    ".balign 4\n"
    ".global vkvm_mss_profile_blob_size\n"
    "vkvm_mss_profile_blob_size:\n"
    ".long vkvm_mss_profile_blob_end - vkvm_mss_profile_blob\n"
    ".popsection\n");
