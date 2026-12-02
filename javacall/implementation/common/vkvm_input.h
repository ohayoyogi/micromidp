/*
 * Where input comes from.
 *
 * The mirror of vkvm_video.h. Video is a thing the port hands out; input is a thing the
 * embedder hands in. Both are one narrow interface so that the target-specific half is a
 * single file and nothing else has to know which target it is.
 *
 * Unlike video, there is nothing for this port to IMPLEMENT: MIDP supplies
 * javanotify_key_event and javanotify_pen_event, and the linker asks the platform for no
 * javacall_input_* at all in this configuration (the text-field and predictive-input
 * subsystems are off). So the whole of "input" is deciding which physical button means
 * which J2ME key and calling in. These wrappers exist to give that call one place to live
 * -- and to keep the button map out of the Java side.
 *
 * THE BUTTON MAP BELONGS HERE, NOT IN THE MIDLET LAYER. That is settled: on the miniJVM
 * side it started in MIDPath and had to be moved into the core, because it has to agree
 * with libretro's SET_INPUT_DESCRIPTORS and with the frontend's own reserved combinations
 * -- on the Vita, L+R+START+SELECT opens RetroArch's menu, and a build that also gave
 * those four to soft keys quit the MIDlet every time the menu was opened. Keeping the map
 * next to the frontend code is what makes that checkable.
 */

#ifndef VKVM_INPUT_H
#define VKVM_INPUT_H

#include <javacall_keypress.h>
#include <javacall_penevent.h>

/**
 * Deliver a key.
 *
 * Safe from any thread: in slave mode this posts to MIDP's event queue rather than
 * running Java, so it returns immediately and does not need the VM to be between slices.
 *
 * Press and release are separate events and MIDP expects both -- a MIDlet that only ever
 * sees JAVACALL_KEYPRESSED will treat the key as held down forever, which in a game shows
 * up as a character that will not stop walking.
 */
void vkvm_send_key(javacall_key key, javacall_keypress_type type);

/**
 * Keys held now, in the bit layout of the KDDI profile's PhoneSystem.getKeyState():
 * keys pressed through vkvm_send_key() and not yet released.
 */
unsigned int vkvm_key_bits(void);

/** Forget held keys when starting a VM session, without posting input events. */
void vkvm_clear_key_bits(void);

/** Press then release, for a source that has no notion of holding a key. */
void vkvm_tap_key(javacall_key key);

/**
 * Deliver a pointer event, in screen pixels.
 *
 * Declared even though nothing calls it yet, because the Vita has a touchscreen and the
 * existing core already synthesises pointer events from it; javacall_lcd reports pen
 * support for that reason and the two have to stay consistent.
 */
void vkvm_send_pen(int x, int y, javacall_penevent_type type);

#endif /* VKVM_INPUT_H */
