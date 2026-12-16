# KDDIP M3D depth target regression

This is a manual test for the Linux runtime. Non-Linux builds keep the old
native depth buffer and intentionally do not pass the cross-target isolation checks.
Use the class libraries and runtime from a fresh KDDIP-enabled Linux build. Example on an
x86-64 development machine (which builds the i386 VM):

```sh
export JDK8=/path/to/jdk8
export USE_KDDIP=true
export LINUX_BUILD_ROOT="$PWD/build/linux-kddip"
export LINUXDEV_BUILD_ROOT="$PWD/build/linuxdev-kddip"
scripts/build-phoneme-linux.sh
make -C targets/linuxdev WAYLAND=0 runtime
profiles/kddi/tests/m3d-depth/run.sh \
  "$LINUXDEV_BUILD_ROOT/i386/runtime/micromidp-linuxdev" \
  "$LINUX_BUILD_ROOT"/i386/cldc/javacall_*/dist/lib/cldc_classes.zip \
  "$LINUX_BUILD_ROOT/i386/midp/classes.zip"
```

The test creates a MIDlet with ordinary triangles and checks frame contents on the
actual Java-to-native drawing path. Same-size and differently sized Images do not
share their depth. Two Graphics wrappers of one Image do share its pass. Finishing
or flushing another Image does not reset it, and image draws before the screen pass
finishes do not reset the screen's depth.

This does not change the documented immediate-draw approximation of `update=false`.
The test uses the Linuxdev simulated LCD and does not test display hot-plugging or a
physical display resize.
