# micromidp

[日本語](README.md)

**Run J2ME (MIDP 2.0) applications on RP2350 and ESP32-S3 microcontrollers, and on PS Vita.**
Built on Sun's phoneME (CLDC HI + MIDP), micromidp connects the runtime to each environment's display, input and storage.
A Windows development frontend lets you display and interact with a sample MIDlet.

## What you can do

- Run MIDlets (J2ME applications) on supported hardware.
- Interact with a sample on Windows, or check startup and rendering with a Linux headless frontend.
- Compile Java sources into MIDlets and develop applications for the hardware.

Compatibility depends on the device and the APIs an application uses.
**This does not run every mobile phone application unchanged.**
**This project implements a subset of MIDP 2.0.** Initial HTTP support is planned for Linux; other targets are outside this implementation scope. See [support status](docs/STATUS.md) for verified capabilities and plans.
KDDI/EZplus (`.kjx`) and DoJa are unsupported. See [support status](docs/STATUS.md) for
audio support and limitations including networking and Japanese text.

## Try it

The detailed guides below are currently in Japanese.

| Goal | Start here | Result |
|---|---|---|
| Display and interact with a sample on a PC | **[Windows guide](docs/WINDOWS.md)** | Hello MIDlet with key input |
| Check startup and rendering on Linux | [Linux stack](docs/LINUX.md) → [test frontend](targets/libretro/README.md) | Headless execution, separate from interactive use |
| Run on a microcontroller | **[Choose and set up a board](docs/SETUP.md)** | Wiring, build and flashing |
| Run on PS Vita | [Build the libretro core](targets/libretro/README.md) | VPK with the core integrated into RetroArch |
| Write a MIDlet | [MIDlet development](docs/MIDLET-DEVELOPMENT.md) | Compile, preverify and package a JAR |

The Windows guide includes building from source. Building the container also requires phoneME build outputs.
Each guide lists its tools and CPU requirements.

## Supported environments

There are hardware execution records for Pico 2, RP2350-USB-A, RP2350B-MINI-A, YD-ESP32-23, ESP32-S3-Nano and PS Vita.
Pico 2 has been tested with PlanetJump at 176×220, including controls and audio output. Other configurations, such as Pico Plus 2, remain unverified on hardware.
**Check the [support table](docs/STATUS.md) for the scope of execution, input and application-manager verification.**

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
