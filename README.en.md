# micromidp

[日本語](README.md)

**Feature-phone Java on a breadboard.**

micromidp runs J2ME (CLDC 1.1 / MIDP 2.0) applications on microcontrollers such as the Raspberry Pi Pico 2 and the ESP32-S3, and on a Raspberry Pi.
Built on Sun's phoneME (CLDC HI + MIDP), it connects the runtime to each environment's display, input, sound and storage.
It targets standard MIDP 2.0 (a subset of it); the proprietary APIs of Japanese i-appli (DoJa) and EZ apps (KDDI) are not supported.

## What you can do

Browse the [sample catalog](samples/README.md) for game, diagnostic, and Hello sources.

- Run MIDlets (J2ME applications) on supported hardware.
- Interact with a sample on Windows, or check startup and rendering with a Linux headless frontend.
- Compile Java sources into MIDlets and develop applications for the hardware.

Compatibility depends on the device and the APIs an application uses.
**This does not run every mobile phone application unchanged.**
**This project implements a subset of MIDP 2.0.** Linux HTTP is implemented and verified; Windows has an unverified Winsock implementation, while RP2350, ESP32-S3, and PS Vita remain stubs. See [support status](docs/STATUS.md) for verified capabilities and plans.
KDDI/EZplus (`.kjx`) and DoJa are unsupported. See [support status](docs/STATUS.md) for
audio support and limitations including networking and Japanese text.

## Planned packages

No Release is published yet. To try the current system, use the source build guides below.
Once published, packages will be available from [Releases](https://github.com/ohayoyogi/micromidp/releases).
The planned package contents and limits are in the
[distribution table](docs/DISTRIBUTION.md).
The detailed guides are currently in Japanese.

| What to try | Package | Shortest path | Guide |
|---|---|---|---|
| **Raspberry Pi Pico 2** (minimum) | `micromidp-<version>-pico2.zip` | Wire an ILI9341 display and seven buttons → hold BOOTSEL and plug in USB → copy `micromidp-pico2.uf2` to the drive that appears → PlanetJump starts | [Pico 2 setup](docs/SETUP-PICO2.md) |
| **Raspberry Pi 4 / Pi 2** (32-bit RetroArch) | `micromidp-<version>-linux-sbc.tar.gz` | Extract → `./run.sh samples/planetjump.jar` | [Linux SBC](docs/LINUX-SBC.md) |
| **Windows** (a look before buying parts) | `micromidp-<version>-windows-x86.zip` | Install the Visual C++ Redistributable (x86) → extract to a writable folder → double-click `micromidp.cmd` | [Windows guide](docs/WINDOWS.md) |
| **ESP32-S3-Nano** (maximum) | Not distributed; build from source | With Docker, `scripts/package-release.sh esp32s3-nano` → write the `.bin` at 0x0 with esptool | [ESP32-S3-Nano setup](docs/SETUP-ESP32S3-NANO.md) |

The ESP32-S3 firmware combines this GPLv2 project with Apache License 2.0 ESP-IDF. Because
those licenses are incompatible, the binary is not redistributed. Build it from source with
`scripts/package-release.sh esp32s3-nano` to check the maximum configuration and its
effective settings. The result is written to `out/verify/` and is not attached to a
GitHub Release. See [release packaging](docs/RELEASE.md) for the licensing rationale and
the boundary between release packages and verification artifacts.

To replace the MIDlet in a newly prepared microcontroller package, see
[custom image generation](docs/CUSTOM-IMAGE.md). It uses `uv` and a preverified JAR; it does
not rebuild or flash firmware.

## Build and run from source

| Goal | Start here | Result |
|---|---|---|
| Display and interact with a sample on a PC | **[Windows guide](docs/WINDOWS.md)** | Hello MIDlet with key input |
| Try it on a Raspberry Pi 4 / Pi 2 | **[Linux SBC](docs/LINUX-SBC.md)** | Core for 32-bit RetroArch and install steps; see [support status](docs/STATUS.md) for the verified scope |
| Check startup and rendering on Linux | [Linux stack](docs/LINUX.md) → [test frontend](targets/libretro/README.md) | Headless execution, separate from interactive use |
| Find out what to buy | **[Parts list](docs/PARTS.md)** | Parts per stage, substitutes, and what not to buy |
| Run on a microcontroller | **[Choose and set up a board](docs/SETUP.md)** | Wiring, build and flashing |
| Run on PS Vita | [Build the libretro core](targets/libretro/README.md) | VPK with the core integrated into RetroArch |
| Write a MIDlet | [MIDlet development](docs/MIDLET-DEVELOPMENT.md) | Compile, preverify and package a JAR |

How the packages are built is described in [building the packages](docs/RELEASE.md).
Building the container also requires phoneME build outputs. Each guide lists its tools and CPU requirements.

## Supported environments

Execution, rendering, input, audio, and storage have different verification scopes on each target.
See the [support status](docs/STATUS.md) for the current evidence.

See the [feature matrix](docs/FEATURES.md) for constraints when combining screen sizes, audio and the application manager.

## Learn more and contribute

- [Documentation index](docs/README.md): usage, specifications and developer references
- [Build firmware](docs/BUILDING.md)
- [Porting and adding targets](docs/PORTING.md)
- [Checks for changes](CONTRIBUTING.md)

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
