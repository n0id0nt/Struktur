# Android

Work in progress; not yet built on a device.

Done:
- `StrukturPlatform.cmake`: `ANDROID` (NDK toolchain file) defines `PLATFORM_ANDROID`.
- `struktur_add_game` builds `libmain.so` (a shared library) instead of an executable; SDL's activity loads it.
- `Window::GetNativeHandle` hands bgfx the `ANativeWindow`.
- `MountAssets` copies `data.pak` (a zip of the game's assets, packed by the Gradle project into the APK) to internal
  storage and mounts it.
- Shaders are embedded from a desktop build, as for web; bgfx's tools are not built.

To do: the Gradle project (SDL's `android-project` template), an assets-zip task, signing, GLES 3 shader check, and
build and run on a device.

Needs: Android SDK platform, NDK (r27 or newer), CMake and a JDK (Android Studio's bundled one will do).
