# Android

Work in progress. Runs on the emulator (x86_64, GLES 3); not yet tried on a phone.

Done:
- `StrukturPlatform.cmake`: `ANDROID` (NDK toolchain file) defines `PLATFORM_ANDROID`.
- `struktur_add_game` builds `libmain.so` (a shared library) instead of an executable; SDL's activity loads it.
- `Window::GetNativeHandle` hands bgfx the `ANativeWindow`.
- `MountAssets` copies `data.pak` (a zip of the game's assets, packed by the Gradle project into the APK) to internal
  storage and mounts it.
- Shaders are embedded from a desktop build, as for web; bgfx's tools are not built.

- `FileSystem::Init` gives PhysicsFS the app's Java context.
- A game has its own Gradle project (`android/` in Retroactive Rail Constructor): SDL's activity from the engine's SDL,
  CMake with `-DEDITOR=FALSE`, `assets/` zipped to `data.pak`, and release signing from `keystore.properties`.

Build: `JAVA_HOME` at a JDK 17, then `android\gradlew.bat -p android assembleDebug` in the game (Windows build once first, for
the compiled shaders).

To do: try a phone, and touch controls.

Needs: Android SDK platform 35, NDK r30 (30.0.16248370), CMake 3.24 or newer and JDK 17 (Android Studio's bundled JDK is too new for Gradle 8.12).
