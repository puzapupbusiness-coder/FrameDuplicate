# FrameDuplicate for Android

Smoother and clearer games without root, on Android 14 and newer with OpenGL ES 3.1.

The app records the game with Android's own screen sharing, works out the pictures in between on the GPU and shows them
in a window above the game that touches pass through. That window needs the accessibility permission; the app reads
nothing from the screen with it.

## Build

Needs Java 17 or newer, no Android Studio and no Android SDK. On Ubuntu 24.04:

    sudo apt install aapt zipalign apksigner dalvik-exchange
    bash android/build.sh            # out/FrameDuplicate-Android.apk

Without a key of your own the build is signed with a throwaway key. The published versions are signed with the project's
own key, which is not part of this repository. Android only updates an app that carries the same signature, so remove your own
build before you install a published one.

    FD_KEYSTORE=my.jks FD_KEYSTORE_PASS=... bash android/build.sh

`dx` turns the classes into Android's format, so the app's sources must not use lambdas or method references.

For a release, put the signed file in `release/FrameDuplicate-<version>.apk` (only the newest one is kept there). GitHub
adds it to the release as `FrameDuplicate-Android.apk`, the name the updater looks for.

## Where things are

- `src`: the app. `FrameEngine` owns the OpenGL thread, `GlPipeline` finds the motion and draws, `CaptureService` runs a
  session, `OverlayService` is the window above the game, `MainActivity` the two pages.
- `assets`: the shaders. `enhance.frag.glsl` is the Picture page, the others are the frame generation.

## Tests

    bash android/ci.sh                                          # build and the tests that need no phone
    bash android/tests/engine/run.sh 2 logic pictures.raw       # the engine on Mesa, format in EngineTest.java
    bash android/ci.sh emulator                                 # drives the app in a running emulator

GitHub runs the first and the last for every pull request.
