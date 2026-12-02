# micromidp

[日本語](README.md)

**Feature-phone Java on a breadboard.**

microMIDP is a runtime for J2ME (CLDC 1.1 / MIDP 2.0) applications on embedded devices that do not provide a JVM.
Built on Sun's phoneME (CLDC HI + MIDP), it connects the runtime to each device's display, input, sound, and storage.

## What you can do

- Run MIDlets (J2ME applications) on supported microcontrollers and devices.
- Compile Java sources into MIDlets and develop applications for supported hardware.

The standard build targets a subset of MIDP 2.0 and does not support the proprietary DoJa APIs for i-appli.
With KDDIP enabled, it can run some KDDI EZ apps. [Running KJX applications](docs/KJX.md)
Compatibility also depends on the device and the APIs each application uses.

## Distribution

Packages will be published on [Releases](https://github.com/ohayoyogi/micromidp/releases).
The current package candidates, exclusions, and verification criteria are documented in the
[distribution guide](docs/DISTRIBUTION.md).

The ESP32-S3 firmware combines this GPLv2 project with Apache License 2.0 ESP-IDF. Because
those licenses are incompatible, ESP32-S3 binaries are not redistributed. See [release packaging](docs/RELEASE.md)
for the licensing rationale and the boundary between release packages and source builds.

## Environments

### RP2350 and ESP32-S3 (primary targets)

The primary targets are boards based on RP2350 and ESP32-S3.
See the board guides for wiring, building, and flashing:

- [Pico 2 setup](docs/SETUP-PICO2.md) (minimum configuration)
- [ESP32-S3-Nano setup](docs/SETUP-ESP32S3-NANO.md) (maximum configuration)
- [Other supported boards and common wiring](docs/SETUP.md)

See the [parts list](docs/PARTS.md) when choosing boards and peripherals.

### PS Vita (experimental)

PS Vita is an experimental port to another device without a JVM.
Application and feature support is limited.
See the [PS Vita build guide](targets/libretro/README.md).

### Linux devices without Android (experimental)

A frontend runs on the Linux framebuffer (fbdev) and evdev, or in a Wayland window with a keyboard.
The first target is a KYOCERA KYF31 feature phone running its own Linux userland.
See [the Linux device frontend](docs/LINUX-DEVICE.md) and [starting from a launcher](docs/LINUX-DEVICE-LAUNCHER.md) (both in Japanese).

### Development and verification hosts

Linux and Win32 are host environments for developing and verifying the platform ports and MIDlets.

- [Build and verify the Linux stack](docs/LINUX.md)
- [Use RetroArch on a Linux SBC](docs/LINUX-SBC.md)
- [Run applications and check input on Win32](docs/WINDOWS.md)

## MIDlet development

Use the [sample catalog](samples/README.md) for game, diagnostic, and Hello sources.
[MIDlet development](docs/MIDLET-DEVELOPMENT.md) covers compilation, preverification, and JAR creation.

To replace a MIDlet in a prepared microcontroller package, see
[custom image generation](docs/CUSTOM-IMAGE.md). With a package's `image-kit/` and `uv`,
you can package a preverified JAR without recompiling the firmware.

## Support status

Execution, rendering, input, audio, and storage have different verification scopes on each target.

- Per-environment verification results and API coverage: [support status](docs/STATUS.md)
- Per-board capabilities and combination constraints: [feature matrix](docs/FEATURES.md)

## Developer documentation

- [Documentation index](docs/README.md): usage, specifications, and developer references
- [Build firmware](docs/BUILDING.md)
- [Porting and adding targets](docs/PORTING.md)
- [Build packages](docs/RELEASE.md)
- [Checks for changes](CONTRIBUTING.md)

## License and acknowledgements

[GNU GPL version 2](LICENSE). This Git history starts at a fixed
[magicus/phoneME](https://github.com/magicus/phoneME) commit and directly tracks phoneME
and microMIDP changes in one source tree.
Thanks to Sun Microsystems for phoneME, and to the developers of littlefs, Pico SDK, ESP-IDF, and libretro.
See each dependency's distribution for its license terms.

The PlanetJump game (`samples/planet-jump`) and the StarRaid game source
(`samples/starraid/src/StarRaidMIDlet.java`) are separately licensed under the [MIT License](samples/planet-jump/LICENSE)
([StarRaid notice](samples/starraid/LICENSE)), Copyright (c) 2026 ohayoyogi. The runtime and other
source components remain under the GPLv2 or their respective component licenses.
