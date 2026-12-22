# Changes

## 4.39

This release holds three versions: 4.37, 4.38 and 4.39.

### 4.39: Android and the Picture page
- **New: Android**, without root, for Android 14 or newer. This is a first version: it has not been tried on a real
  phone yet, so expect rough edges. It updates itself inside the app like the others.
- **New page: Picture Enhancement**, on Windows, Mac and Android. Sharpening, vibrance, contrast and brighter dark
  areas, with the presets Sharp, Vivid and Dark scenes. It also works with frame generation switched off.

### 4.38: old versions
- FrameDuplicate finds older copies of itself and of FrameBoost and offers to remove them. On Windows they go to the
  Recycle Bin, on a Mac to the Trash. Newer copies and the running one are never touched.

### 4.37: better pictures in between
- When the light changes (an explosion, a lamp, walking out of a cave) the motion search now follows the shapes and
  not the brightness. On our test scenes that is 2 to 3 dB closer to the real picture.
- Scene changes are recognised more reliably.
- Mac and Android: sharper result where the picture is analysed at a smaller size.
- **Auto at half rate**: every second refresh of the display, for less work on the graphics card.

We looked at how AMD FSR 3 and AFMF, Lossless Scaling and LSFG-Android work. The sharpening follows the idea of AMD's
CAS. AMD's way of handling hidden areas was tried too, but made our pictures no better, so it is not used. No code
was copied from any of them.

**On a Mac**, macOS asks for the Screen Recording permission again after the update.

## 4.36

**Updates inside the app, on Windows and Mac**
- FrameDuplicate looks for a newer version when it starts, and when you press **Check for updates** at the bottom.
- **Update now** downloads it, checks the file, replaces the app and opens it again. Your settings stay.
- The first start takes over the settings of an older version: FrameBoost on both systems, 4.35 on Windows.

**Coming from 4.35 or FrameBoost:** those versions cannot update themselves. Download 4.36 once by hand, after that
updates come inside the app.

On a Mac, macOS asks for the Screen Recording permission again after each update.

## 4.35

First public version, under the name FrameDuplicate (before: FrameBoost). One version number for Windows and Mac.

**Mac**
- Steadier motion: drawing has its own thread, and after a hitch the picture catches up instead of jumping.
- Crosshair, hotbar, maps and see-through panels hold still better while turning.
- Better pictures in fast camera turns, above all near the borders of the picture.
- Auto steps aside when the game is already as fast as the display.
- The analysis gets lighter when the graphics card is busy, and finer again when there is room.
- Own settings for Minecraft, Roblox, Fortnite, Dead by Daylight, Counter-Strike and Valorant.

**Windows**
- New name. The frame generation itself is the same as in FrameBoost 4.34.
