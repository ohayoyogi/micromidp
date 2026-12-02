/*
 * What you hand runMidlet, and what has to exist before you do.
 *
 * Three targets start the same VM in the same four ways -- install a suite, run the
 * application manager, run a suite by ID, run the only suite there is -- and until now
 * each wrote out the argument vectors itself. They agreed, which is the problem: nothing
 * made them agree, and the twelve-file list in seed_manager() was identical in all three
 * by inspection rather than by construction. A thirteenth file would have been added to
 * one of them.
 *
 * WHAT IS HERE AND WHAT IS NOT
 *
 * Here: everything that answers "what does MIDP need to be told". Property loading, the
 * manager's resources, and the argument vectors. None of it knows what is driving it.
 *
 * Not here: THE LOOP. That is the one part that genuinely differs, and it differs for a
 * reason rather than by accident -- a microcontroller owns its main() and blocks until the
 * session ends, while a libretro core is called once per frame and must return. Expressing
 * both as one function would mean inventing a scheduler to hide the difference, which is
 * more code than the duplication it removes. Each target keeps its own loop; they are
 * about forty lines each and they are not the same forty lines.
 *
 * Also not here: storage. Mounting littlefs, finding the frontend's save directory and
 * seeding a vpk's read-only files into a writable place are three unrelated problems that
 * happen to end with a path. The path is what this file takes.
 */

#ifndef VKVM_AMS_H
#define VKVM_AMS_H

#include <stddef.h>

/**
 * Load the property database, and set the pool size in it.
 *
 * CALL THIS BEFORE EVERY SESSION, not once at startup. The VM's shutdown calls
 * javacall_finalize_configurations() and throws the database away, so the session after an
 * install would begin with nothing -- and it does not report that nothing was read. It
 * reports one missing property, which reads as a typo in the file that was never opened.
 *
 * The pool is overridden in memory rather than edited into the file because it is a
 * property of the board or of the frontend's settings, not of the shipped configuration.
 * Note that javacall_set_property marks the database dirty and finalization writes the
 * whole thing back, so ini_path must be somewhere writable -- on a Vita the shipped copy
 * is inside the vpk, behind a read-only mount, and the write-back fails once per session.
 *
 * @param ini_path  jwc_properties.ini, in a writable location
 * @param pool_kb   MAIN_MEMORY_CHUNK_SIZE, in KB. The heap plus about 32KB (measured)
 * @return non-zero on success
 */
int vkvm_ams_load_properties(const char *ini_path, int pool_kb);

#if defined(_WIN32) || defined(__linux__)
/** Initialize CLDC with the PC frontend's VM timer interval for this session. */
void vkvm_ams_init_pc_vm(void);
#endif

/**
 * Copy the application manager's resources to where it looks for them.
 *
 * The manager reads its icons out of the suite store rather than out of lib/, and a static
 * initialiser throws NullPointerException before it has a screen if they are missing -- so
 * the failure arrives as a stack trace from a class that has nothing to do with icons.
 *
 * Files already present are left alone, so this is safe to call on every boot. Missing
 * sources are skipped silently: a build with no manager does not need them, and a build
 * that does will fail loudly enough on its own.
 *
 * @param from_dir  where they shipped, usually <storage>/appdb
 * @param to_dir    the suite store
 * @return how many were copied
 */
int vkvm_ams_seed_manager(const char *from_dir, const char *to_dir);

/** Select the preloaded single MIDlet, preserving the KJX suffix for the installer. */
void vkvm_ams_boot_content_url(char *url, size_t capacity, const char *storage_root);

/**
 * The VM's heap argument, as runMidlet wants it.
 *
 * In KB rather than MB: CLDC's parse_size takes K as readily as M (Globals.cpp), and the
 * targets that matter cannot express their heap in whole megabytes.
 *
 * BOTH SESSIONS NEED IT. The installer is a MIDlet and runs in its own VM, so giving the
 * heap only to the session that follows leaves the installer on the VM's built-in default
 * -- and the failure is "Could not allocate VM heap" during the install, which reads as
 * the heap setting being wrong when it was never applied.
 *
 * Returns a pointer to storage that stays valid: the VM keeps the pointer past the call.
 * One buffer, so a second call invalidates the first -- which is correct here, because
 * every caller builds one vector and starts it.
 */
char *vkvm_ams_heap_arg(int heap_kb);

/*
 * Argument vectors.
 *
 * Each fills argv and returns argc. argv must have room for VKVM_AMS_MAX_ARGV entries, and
 * the strings it points at must outlive the session -- the VM does not copy them.
 */
#define VKVM_AMS_MAX_ARGV 8

/**
 * Install a suite.
 *
 * THE URL NEEDS FOUR SLASHES: file:////path/to.jar. FileInstaller.getUrlPath() strips
 * "file:///" as eight characters, so three leave an absolute path looking relative. This
 * has been hit on three different machines and it is the same bug each time.
 */
int vkvm_ams_argv_install(char **argv, int heap_kb, const char *url);

/**
 * Run MIDP's own application manager: the list, the launcher, the details, the removal.
 *
 * jad_path may be NULL, and passing it is worth the trouble. The manager shows a splash
 * screen when getAppProperty("logo-displayed") returns null, which for the internal suite
 * it always does unless the first MIDlet argument names a .jad. That splash is cleared by
 * a java.util.Timer which was measured not to fire -- 26 seconds of it on a Vita -- so
 * without the .jad the manager may never appear at all.
 */
int vkvm_ams_argv_manager(char **argv, int heap_kb, const char *jad_path);

/**
 * Run an installed suite.
 *
 * suite_id NULL or empty runs the first suite in the store instead, which is right exactly
 * when there is only one -- the state a store that has just been created is in.
 *
 * No class name either way, so MIDP runs the suite's first MIDlet and nothing here has to
 * read a manifest.
 */
int vkvm_ams_argv_suite(char **argv, int heap_kb, const char *suite_id);

#endif /* VKVM_AMS_H */
