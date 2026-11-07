# micromidp

[日本語](README.md)

**Feature-phone Java on a breadboard.**

microMIDP is a runtime for MIDP applications on embedded devices that do not provide a JVM.
Built on Sun's phoneME (CLDC HI + MIDP), it connects the runtime to each device's display, input, sound and storage.

## What you can do

- Run MIDlets (J2ME applications) on supported hardware.
- Compile Java sources into MIDlets and develop applications for the hardware.

Compatibility depends on the device and the APIs an application uses.
See [support status](docs/STATUS.md) for API coverage and verification results for each device.

## Distribution

We publish packages on [Releases](https://github.com/ohayoyogi/micromidp/releases).
The current package scope, exclusions, and verification evidence are in the
[distribution guide](docs/DISTRIBUTION.md).

The ESP32-S3 firmware combines this GPLv2 project with Apache License 2.0 ESP-IDF. Because
those licenses are incompatible, the binary is not redistributed. See [release packaging](docs/RELEASE.md)
for the licensing rationale and the boundary between release packages and source builds.

## Environments

### RP2350 and ESP32-S3

The primary targets are boards based on RP2350 and ESP32-S3.
See the board guides for wiring, building and flashing:

- [Pico 2 setup](docs/SETUP-PICO2.md)
- [ESP32-S3-Nano setup](docs/SETUP-ESP32S3-NANO.md)
- [Other supported boards and wiring](docs/SETUP.md)

See the [parts list](docs/PARTS.md) when choosing boards and peripherals.

### PS Vita

PS Vita is an experimental port to another device without a JVM.
Application and feature support is limited.
See the [PS Vita build guide](targets/libretro/README.md).

### Linux devices without Android

A frontend uses the Linux framebuffer (fbdev) and evdev, or a Wayland window and keyboard.
The first target is a KYOCERA KYF31 feature phone booted into its own Linux userland.
See [the Linux device frontend](docs/LINUX-DEVICE.md) (Japanese) for usage and
[the status table](docs/STATUS.md) for what has been verified.

### Development and verification hosts

Linux and Win32 are host environments for developing and verifying the platform ports and MIDlets.

- [Build and verify the Linux stack](docs/LINUX.md)
- [Use RetroArch on a Linux SBC](docs/LINUX-SBC.md)
- [Run applications and check input on Win32](docs/WINDOWS.md)

## MIDlet development

Use the [sample catalog](samples/README.md) for game, diagnostic, and Hello sources.
[MIDlet development](docs/MIDLET-DEVELOPMENT.md) covers compilation, preverification and JAR creation.

To replace a MIDlet in a prepared microcontroller package, see
[custom image generation](docs/CUSTOM-IMAGE.md). It uses `uv` and a preverified JAR; it does
not rebuild or flash firmware.

## Support status

Execution, rendering, input, audio, and storage have different verification scopes on each target.
See the [support status](docs/STATUS.md) for the current evidence.

See the [feature matrix](docs/FEATURES.md) for constraints when combining screen sizes, audio and the application manager.

## Developer documentation

- [Documentation index](docs/README.md): usage, specifications and developer references
- [Build firmware](docs/BUILDING.md)
- [Porting and adding targets](docs/PORTING.md)
- [Checks for changes](CONTRIBUTING.md)
- [Build packages](docs/RELEASE.md)

## License and acknowledgements

[GNU GPL version 2](LICENSE). This Git history starts at a fixed
[magicus/phoneME](https://github.com/magicus/phoneME) commit and directly tracks phoneME
and the micromidp changes in one source tree.
Thanks to Sun Microsystems for phoneME, and to the developers of littlefs, Pico SDK, ESP-IDF and libretro.
See each dependency's distribution for its license terms.

The PlanetJump game (`samples/planet-jump`) and the StarRaid game source
(`samples/starraid/src/StarRaidMIDlet.java`) are separately licensed under the [MIT License](samples/planet-jump/LICENSE)
([StarRaid notice](samples/starraid/LICENSE)), Copyright (c) 2026 ohayoyogi. The runtime and other
source components remain under the GPLv2 or their respective component licenses.
