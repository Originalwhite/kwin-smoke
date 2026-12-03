# kwin-smoke

A KDE Plasma 6 (KWin) port of the **smoke** window animation from
[hyprimate](https://github.com/JustinBacher/hyprimate) by Justin Bacher.

Windows turn into a GPU-simulated smoke fluid. Closing windows dissolve and drift off, opening
windows form out of a swirling cloud, and dragged or resized windows break up into smoke that
condenses back when they stop. By default the smoke takes its colours from the window itself.

**[Watch the demo video](media/demo.mp4)**
https://github.com/user-attachments/assets/c661d1a3-7eef-416d-9cb7-2ce31a03a9e9

The fluid simulation, shaders and animation choreography come from hyprimate and are used nearly
verbatim. This project adds the KWin plumbing around them, plus a few extras.

## What's different from hyprimate

- Runs as a KWin effect plugin instead of a Hyprland plugin.
- **Screen walls** (optional): smoke can't pass through the screen edges and spreads along them.
- **Show window right away** (optional): the real window fades in while the smoke is still
  forming, so it's usable almost immediately.
- **Fade-out time** is configurable (hyprimate uses a fixed 0.6 s).
- A settings page in System Settings.

Every change to hyprimate's own files is marked with a `kwin port` comment.

## Requirements

- KDE Plasma 6 / KWin 6.8 on Wayland with OpenGL compositing. KWin's plugin API changes between
  releases, so rebuild after Plasma updates. Other 6.x versions may need small fixes.
- CMake 3.25+, Ninja, a C++23 compiler, extra-cmake-modules, and the KWin, Qt 6 and KF6
  development files. On Arch/CachyOS these come with:

      sudo pacman -S --needed base-devel cmake ninja extra-cmake-modules kwin qt6-base

## Build and install

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
          -DCMAKE_INSTALL_PREFIX=/usr -DVulkan_INCLUDE_DIR=/usr/include
    cmake --build build
    sudo cmake --install build

`-DVulkan_INCLUDE_DIR` works around KWin's CMake package asking for Vulkan headers, which this
effect doesn't use. Install `vulkan-headers` instead if you prefer.

Log out and back in after installing or updating: KWin keeps an already loaded plugin in memory.

Then open **System Settings → Desktop Effects**, enable **Smoke**, and disable **Scale** and
**Fade** (the default open/close animations) so they don't play on top of it. The configure
button next to Smoke opens its settings.

### Uninstall

    sudo rm /usr/lib/qt6/plugins/kwin/effects/plugins/hyprsmoke.so \
            /usr/lib/qt6/plugins/kwin/effects/configs/kwin_hyprsmoke_config.so

If the effect ever misbehaves, this disables it immediately:

    kwriteconfig6 --file kwinrc --group Plugins --key hyprsmokeEnabled false
    qdbus6 org.kde.KWin /KWin reconfigure

## Settings

![The kwin-smoke settings page in System Settings](media/settings.png)

All settings live in `~/.config/kwinrc` under `[Effect-hyprsmoke]` and can be changed in the
settings page or with `kwriteconfig6`.

| Key | Default | Meaning |
| --- | --- | --- |
| `Color` | `0x00000000` | ARGB tint. Zero uses the window's colours; alpha sets tint strength. |
| `Density` | `1.5` | Optical thickness of the smoke. |
| `Turbulence` | `0.75` | Strength of folds and curling eddies. |
| `Trail` | `0.65` | Amount of smoke shed into the wake. |
| `Variation` | `0.5` | Randomness between animations. |
| `GridResolution` | `480` | Fluid cells along the longer side. Higher is sharper and costs more GPU time. |
| `OpenDuration` | `1400` | Opening animation, ms. |
| `InstantOpen` | `true` | Fade the real window in while the smoke forms. |
| `CloseDuration` | `1600` | Closing animation, ms. |
| `FadeOut` | `1400` | How long the last closing smoke lingers, ms. |
| `CloseDirection` | `bottom` | `inside` (swirl away in place), `bottom`, `top`, `left` or `right`. |
| `Walls` | `true` | Screen edges stop the smoke. |
| `Movement` | `true` | Turn windows to smoke while dragging or resizing. |
| `Strength` | `0.85` | How readily motion unravels a window. |
| `Mass` | `0.6` | Size of the gathered smoke body, as a fraction of the window. |
| `Roundness` | `0.35` | 0 keeps the window's proportions, 1 rounds the body into a ball. |
| `Reform` | `0.48` | Seconds for moving smoke to condense back into the window. |

## How it works

For every animating window, the effect each frame:

1. renders the window into a snapshot texture (`effects->drawWindow` into an offscreen framebuffer);
2. steps hyprimate's fluid simulation (velocity, divergence, pressure, projection, advection and
   dye passes) on a grid covering the window plus a margin;
3. composites smoke and window material into a canvas covering the whole fluid domain;
4. draws that canvas in place of the window.

All raw GL work is wrapped in a state guard, so KWin's own rendering is left untouched.

| Path | Contents |
| --- | --- |
| `src/hyprimate/` | hyprimate's smoke code (animation planner and GPU material) |
| `shaders/` | hyprimate's GLSL ES 3.00 shaders, inlined into the build by `cmake/embed_shaders.cmake` |
| `src/smokeeffect.*` | the KWin effect |
| `src/smokesettings.h` | settings and defaults, shared with the settings page |
| `src/config/` | the System Settings page |

## Development

`dev/nested.sh` starts a throwaway nested KWin in a window, loading the freshly built plugin
straight from `build/` without installing anything. If the effect crashes, only that window
goes down.

    dev/nested.sh --exit-with-session dev/cycle.sh

`dev/cycle.sh` opens a light backdrop (the smoke is window-coloured, so it is hard to see on black),
a window to drag around, and a calculator that opens and closes every few seconds. Set
`HYPRSMOKE_DUMP=<dir>` to save the snapshot and canvas of an animation as PNGs at fixed frames.

Logs: `journalctl --user -b -o cat | grep -a smoke`.

## Credits and licence

- Smoke simulation, shaders and animation design: **Justin Bacher**,
  [hyprimate](https://github.com/JustinBacher/hyprimate), MIT licence. See `LICENSE.hyprimate`.
- KWin port: Originalwhite, built together with Claude (Anthropic).

This port is released under the MIT licence as well (see `LICENSE`).
