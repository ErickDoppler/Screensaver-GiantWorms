# Giant Worms

A Windows screensaver: a radioactive sea, machine-grown worms hundreds of metres tall coming up out of it, and a
thirty-metre foiling yacht that they are measured by. Everything you see is built and drawn by the program itself:
no video, no downloaded models or textures.

![Worms coming up out of the sea](docs/sea.jpg)
![At the helm of the yacht](docs/helm.jpg)
![The eye](docs/eye.jpg)

## Get it

Download `GiantWorms-<version>.zip` from the
[latest release](https://github.com/ErickDoppler/Screensaver-GiantWorms/releases/latest) and unzip it. It holds
`GiantWorms.scr` and `GiantWorms.exe`, the same program under two names.

- **Run it:** start `GiantWorms.exe`.
- **Install it as your screensaver:** put `GiantWorms.scr` in a folder where it can stay, right-click it and choose **Install**.
- The file is not code-signed, so Windows SmartScreen may warn about it the first time.

**It ends only with Esc.** Moving the mouse or pressing a key takes the camera, it does not close the screensaver.

Needs 64-bit Windows and a graphics card with OpenGL 3.3. A VR headset with an OpenXR runtime is optional: it is
looked for at the start and then every 15 seconds, when you start the program yourself. As the screensaver it does
not look: press V. V also puts it away; `--novr` never looks for one.

## Controls

| Key | |
|---|---|
| 1 | at the helm of the yacht |
| 2 - 9 | low on the water, at its foot, along its flank, the eye, the jaws, the crown, where it dives, under the arch |
| 0 | one long ride along the worm |
| Enter | back to the film |
| Mouse | look round |
| Wheel | zoom |
| W A S D, Space, Ctrl | fly (at the helm: W/S power, A/D steer) |
| Shift | faster (at the helm: jets) |
| Q / E | slower / faster flying |
| J | ten times as fast, on and off |
| V | headset on and off |
| Print Screen | save the picture beside the program, and copy it |
| F1 | help |
| Esc | end |

Left alone at the helm for 30 seconds, the yacht sails herself.

## Build

Double-click `build.cmd`, or from a terminal:

```bat
build.cmd
```

It uses `g++`, CMake and Ninja from your `PATH`; whatever is missing is downloaded to `%TEMP%\GiantWorms-tools`
(SHA-256 checked, nothing is installed). CMake fetches the SDL3 source. The result is `build\GiantWorms.scr`
and `build\GiantWorms.exe`.

## What is where

| Folder | |
|---|---|
| `src/saver` | the screensaver: cameras and controls, the sea and sky, the yacht |
| `src/world`, `src/shaders` | the worm: its shape, movement and skin |
| `src/vr` | the headset (OpenXR) |
| `src/core`, `src/gfx`, `src/render` | logging, OpenGL, text |

The worms come from the MegaCities project, where they live in the same sea.

## License

[MIT](LICENSE). Third-party code keeps its own licences: see [THIRD-PARTY.md](THIRD-PARTY.md).
