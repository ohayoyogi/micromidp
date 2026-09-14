/*
 * The control surface this port exposes to whoever embeds it.
 *
 * javacall is the interface phoneME calls DOWN into. This header is the small interface
 * the other way: the things an embedder -- the libretro core, or a bare main() -- has to
 * tell the port before the VM starts, because javacall has no way to ask.
 *
 * Everything here must be set before javacall_dir_get_root_path is first called, which in
 * practice means before the VM is created. MIDP reads the storage root once, on the way
 * up, exactly like MIDPath reads the screen size once when the toolkit is built.
 *
 * Keeping this separate from the javacall headers is deliberate: those are upstream's and
 * are not ours to extend. A port that grows its own additions into them cannot be
 * rebased.
 */

#ifndef VKVM_JAVACALL_H
#define VKVM_JAVACALL_H

/**
 * Where MIDP keeps everything it persists: installed suites, RMS, its own bookkeeping.
 * The directory must exist and be writable.
 *
 * On a libretro core this is the frontend's save directory. On a bare build it defaults
 * to $VKVM_STORAGE_ROOT, then to "./appdb", which is where phoneME's own linux builds
 * put it -- so an unconfigured run behaves the way the upstream builds do rather than
 * failing in a way that needs explaining.
 */
void vkvm_set_storage_root(const char *path);

/**
 * Where the read-only resources live: the skin images and the property files that MIDP
 * loads at startup.
 *
 * Separate from the storage root because the two have different media. On the Vita this
 * one is under app0: -- read-only, and a write attempt against it raises
 * "open file error" rather than failing gracefully. Conflating them is how that gets
 * discovered on hardware instead of here.
 *
 * Defaults to $VKVM_CONFIG_ROOT, then to "./lib".
 */
void vkvm_set_config_root(const char *path);

/** Current storage root, never NULL. */
const char *vkvm_get_storage_root(void);

/** Current config root, never NULL. */
const char *vkvm_get_config_root(void);

#endif /* VKVM_JAVACALL_H */
