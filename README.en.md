# micromidp

[日本語](README.md)

**Feature-phone Java on a breadboard.**

microMIDP is a runtime for MIDP applications on embedded devices that do not provide a JVM.
Built on Sun's phoneME (CLDC HI + MIDP), it connects the runtime to each device's display, input, sound and storage.

## What you can do

- Run MIDlets (J2ME applications) on supported hardware.
- Interact with a sample on Windows, or check startup and rendering with a Linux headless frontend.
- Compile Java sources into MIDlets and develop applications for the hardware.

Compatibility depends on the device and the APIs an application uses.
See [support status](docs/STATUS.md) for API coverage and verification results for each device.

## Distribution

Published packages, when available, are listed on [Releases](https://github.com/ohayoyogi/micromidp/releases).
The current package scope, exclusions, and verification evidence are in the
[distribution guide](docs/DISTRIBUTION.md).

The ESP32-S3 firmware combines this GPLv2 project with Apache License 2.0 ESP-IDF. Because
those licenses are incompatible, the binary is not redistributed. See [release packaging](docs/RELEASE.md)
for the licensing rationale and the boundary between release packages and source builds.

## Environments

- [Pico 2 setup](docs/SETUP-PICO2.md): minimum wiring, build and flashing
- [ESP32-S3-Nano setup](docs/SETUP-ESP32S3-NANO.md): maximum source build and flashing
- [Other microcontrollers](docs/SETUP.md): board selection and setup
- [Linux SBC](docs/LINUX-SBC.md): 32-bit RetroArch setup
- [Windows guide](docs/WINDOWS.md): run without buying hardware
- [Linux stack](docs/LINUX.md): build and verify the host stack
- [PS Vita core](targets/libretro/README.md): build the libretro core
- [Parts list](docs/PARTS.md): choose boards and peripherals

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
