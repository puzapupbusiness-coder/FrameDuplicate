<p align="center"><img src="docs/icon.png" width="110" alt="FrameDuplicate icon"></p>
<h1 align="center">FrameDuplicate</h1>
<p align="center">Frame generation for any game or window, on Windows, Mac and Android.</p>
<p align="center">
  <a href="../../releases/latest"><img src="https://img.shields.io/github/v/release/puzapupbusiness-coder/frameduplicate?label=download" alt="Download"></a>
  <a href="../../actions/workflows/build.yml"><img src="https://github.com/puzapupbusiness-coder/frameduplicate/actions/workflows/build.yml/badge.svg" alt="Build"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue" alt="MIT license"></a>
</p>
<p align="center"><b>English</b> · <a href="README.tr.md">Türkçe</a></p>

FrameDuplicate captures a game window, works out how everything in the picture moves, and shows extra pictures in
between the real ones. A game that runs at 40 FPS then looks smoother on a 120 or 240 Hz display.

It works from the outside: nothing is injected into the game, and no game files are changed.

![The Windows panel, with sample data](docs/panel.png)
<p align="center"><sub>The Windows panel, shown with sample data</sub></p>

## Download

Get the newest version from **[Releases](../../releases/latest)**.

| System | File | Needs |
|---|---|---|
| Windows | `FrameDuplicate-Windows.zip` | Windows 10 (2004) or 11, 64-bit, any DirectX 11 graphics card |
| Mac | `FrameDuplicate-Mac.dmg` | macOS 14 or newer, Apple silicon or Intel |
| Android | `FrameDuplicate-Android.apk` | Android 14 or newer, a strong graphics chip, no root (first version) |

The programs are not signed with a paid certificate, so both systems show a warning the first time.
You can read all of the code here, or [build it yourself](#build-it-yourself).

### Windows

1. Unzip the file and open `FrameDuplicate.exe`. If SmartScreen appears: **More info → Run anyway**.
2. Set your game to **borderless windowed** mode.
3. Pick the window, pick a multiplier, press **Start**.

### Mac

1. Open the DMG and drag FrameDuplicate to Applications.
2. Open it. If macOS blocks it: **System Settings → Privacy & Security → Open Anyway**.
3. Allow **Screen Recording**, then quit and open FrameDuplicate again.
4. Pick the window, pick a multiplier, press **Start**.

### Android

1. Open the APK on the phone and allow the installation.
2. Follow the steps in the app. It needs the accessibility permission so that touches reach the game through its window.
   If the switch is grey: **App info → ⋮ → Allow restricted settings**.
3. Press **Start**, choose **A single app** and pick your game.

### Updates

From version 4.36 on, FrameDuplicate tells you when a new version is out. Press **Update now**: it downloads the new
version, checks it, and opens again with your settings. On a Mac, allow **Screen Recording** again afterwards.
Older versions (4.35 and FrameBoost) cannot do this yet: download the newest version once by hand.

To look for a new version, it asks GitHub when it starts. Nothing about you or your games is sent.

### Shortcuts

| | Windows | Mac |
|---|---|---|
| Start or stop for the window in front | `Ctrl+Alt+F` | `⌃⌥F` |
| Show or hide FPS | `Ctrl+Alt+O` | `⌃⌥O` |

## Features

- **2x, 3x, 4x, 6x** or **Auto**. Auto shows one picture for every refresh of the display, at any game FPS.
- **Fixed things stay fixed.** Crosshair, hotbar, map and text are recognised because they stay put while the world
  moves. They are not dragged along when you turn. Known games get their own settings.
- **Picture page.** Sharpening, vibrance, contrast and brighter dark areas, with presets. Works without frame generation too.
- **Old versions.** Finds older copies and offers to remove them.
- **Calm timing.** After a hitch the picture catches up gently instead of jumping.
- **Smart management.** In Auto it steps aside when the game is already as fast as the display. When the graphics card
  is busy, the analysis gets lighter.
- **English and Turkish** on both systems, eight more languages on Windows.

## Which multiplier?

Start with **2x**. Higher values need more guessing and show more errors in fast motion. A steady game FPS matters most:
a game capped at a steady 40 looks better than one that jumps between 30 and 60.

## Good to know

- Extra pictures make motion **look** smoother. They do not make the game react faster, and they add some delay.
- FrameDuplicate uses the graphics card too. If the game already uses all of it, the game's own FPS can drop.
- Thin or fast objects and the edges of moving things can still show errors.
- The Mac version is new and has been tested far less than the Windows version.
- Nobody can promise how an anti-cheat system reacts to an overlay. In online games, use it at your own risk.

## How it works

```
game window → capture → motion between two frames → fixed elements → picture for this exact moment → overlay
```

1. **Capture**: Windows Graphics Capture or Desktop Duplication on Windows, ScreenCaptureKit on Mac.
2. **Motion**: compute shaders compare small blocks of two frames in both directions, from coarse to fine.
3. **Fixed elements**: each pixel keeps a short history. Edges that stay while the camera moves belong to the screen.
4. **Drawing**: for each display refresh, both real frames are shifted to the right moment and blended.

No neural network is used. The shaders are in [`windows/shaders`](windows/shaders) and
[`mac/Resources/Shaders.metal`](mac/Resources/Shaders.metal).

## Build it yourself

**Windows version**, on Linux or WSL (Ubuntu 24.04):

```sh
sudo apt install g++-mingw-w64-x86-64-posix python3
cd windows && ./build.sh          # makes windows/out/FrameDuplicate.exe
```

**Mac version**, on a Mac with Apple's free Command Line Tools (`xcode-select --install`):

```sh
cd mac && ./build.sh              # makes mac/FrameDuplicate.dmg
```

GitHub builds both on every change, see [Actions](../../actions).

## Folders

| | |
|---|---|
| [`windows/`](windows) | Windows app: C++20, Direct3D 11, Dear ImGui |
| [`mac/`](mac) | Mac app: Swift, Metal, SwiftUI |
| [`android/`](android) | Android app: Java, OpenGL ES 3.1 |
| [`mac/Tests/`](mac/Tests) | automatic check of picture quality and timing on a real Mac |
| [`bench/`](bench) | measures picture quality on test scenes |

## Help

Found a problem? [Open an issue](../../issues/new/choose) and write your system, graphics card, the game, its FPS and the
multiplier. Code changes are welcome, see [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits and license

[MIT](LICENSE). FrameDuplicate started from [ElmujaFGen](https://github.com/Aboltus532/ElmujaFGen) (MIT), which its
Windows version still builds on. It also uses [Dear ImGui](https://github.com/ocornut/imgui) (MIT),
[JSON for Modern C++](https://github.com/nlohmann/json) (MIT) and the [Inter](https://rsms.me/inter/) font (OFL).
