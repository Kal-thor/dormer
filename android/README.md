# Dormer on Android

Debug APKs are built with **KDE Craft** inside **KDE's Android CI container**. KDE recommends this route
(develop.kde.org/docs/packaging/android). Why it was picked:

- Craft's binary cache (`files.kde.org/craft/Qt6/26.12/android/clang/arm64`) has prebuilt Qt 6.11 for
  Android, KF6 (Kirigami, KI18n with libintl/gettext, KCoreAddons), kirigami-addons and qqc2-breeze-style.
  Nothing has to be cross-compiled except Dormer itself.
- The image has a matching SDK/NDK/JDK/host Qt, so nothing gets installed on the host and no root is needed.
- It is the same toolchain KDE's CI uses (`craft-android-qt6-apks.yml`), so moving to invent.kde.org CI later
  only needs `.gitlab-ci.yml` and `.kde-ci.yml`.

## Build

```sh
tools/android-build.sh            # -> build-android/dormer-arm64-debug.apk
tools/android-build.sh --install  # also `adb install -r` to a connected phone
tools/android-build.sh --shell    # shell in the container with craftenv loaded (debugging)
```

Env overrides: `DORMER_ANDROID_BUILD_TYPE` (default `Debug`), `DORMER_CRAFT_ROOT`, `DORMER_ANDROID_IMAGE`,
`DORMER_ANDROID_KEYSTORE`, `ADB`.

What the script does:
1. On the first run only, it bootstraps Craft into `~/Android/craft-qt611-arm64`.
2. It registers `android/craft-blueprints` as a blueprint location.
3. It regenerates `android/breeze-icons.cmake`. That file lists the icon names found in `src/`, and
   `kirigami_package_breeze_icons` bundles those icons into the APK, since Android has no icon theme.
4. In the container, it runs `craft --install-deps dormer` (binary cache), `craft -i dormer` (build from the
   read-only mounted checkout via `dormer.srcDir`) and `craft --package dormer`. The last step runs ECM's
   `create-apk`, which calls androiddeployqt and gradle.
5. It zipaligns the APK, signs it with `~/Android/debug.keystore` (a standard Android debug key, password
   `android`, created on the first run) and copies it to `build-android/`.

A clean rebuild takes about 3 min for C++ and QML, plus gradle time (about 8 min on the first run, faster
after that because `~/Android/gradle-home` is cached).

## Install on the phone

- USB: turn on Developer options, then USB debugging. Run `~/Android/platform-tools/adb devices`, then
  `tools/android-build.sh --install` (or `~/Android/platform-tools/adb install -r build-android/dormer-arm64-debug.apk`).
- Without adb: copy the APK to the phone (KDE Connect or a file share), open it, and allow "install unknown apps".
- Updates install over the old version as long as the same `~/Android/debug.keystore` is used. The version code
  is time-based (ECM).
- Logs: `adb logcat | grep -i -E 'dormer|qt|qml'`.

## Files in this directory

| Path | Purpose |
|---|---|
| `package/AndroidManifest.xml` | Qt 6.11 template; package `io.github.kal_thor.dormer`, label, icon, adjustResize |
| `package/build.gradle` | Qt 6.11 template plus ECM versioning (`versionName` = CMake `PROJECT_VERSION`) |
| `package/res/mipmap-*/ic_launcher*` | Adaptive launcher icon: the stone (`data/icons/io.github.kal_thor.dormer.svg`) on `icon-background.svg`. Regenerate with `tools/android-icons.sh` after changing either |
| `craft-blueprints/dormer/dormer.py` | Local Craft blueprint (deps: kirigami, ki18n, kcoreaddons, kirigami-addons, qqc2-breeze-style) |
| `breeze-icons.cmake` | Generated icon list (do not edit; regenerated on each build) |

The CMake side is the `if(ANDROID)` block at the end of `src/CMakeLists.txt`. It does nothing on desktop.

## Installed toolchain (versions and paths)

| What | Where | Version |
|---|---|---|
| Docker image | `invent-registry.kde.org/sysadmin/ci-images/android-qt611:latest` (docker storage, about 9.1 GB unpacked) | digest `sha256:efa386bc…` |
| ↳ JDK | in image `/usr/lib/jvm/java-17-openjdk-amd64` | OpenJDK 17.0.21 |
| ↳ Android SDK | in image `/opt/android-sdk` | platform android-36, build-tools 36.0.0 |
| ↳ NDK | in image `/opt/android-sdk/ndk/30.0.16248370` | r30, min API 28 |
| ↳ host Qt tools | in image `/opt/nativetooling` | Qt 6.11 |
| Craft root | `~/Android/craft-qt611-arm64` (about 4 GB) | Craft master, cache 26.12, ABI android-clang-arm64 |
| ↳ Qt for Android | Craft root | 6.11.2 |
| ↳ KDE Frameworks | Craft root | 6.32.0 |
| ↳ kirigami-addons / qqc2-breeze-style | Craft root | 1.16.1 / 6.8.3 |
| Gradle cache | `~/Android/gradle-home` | Gradle 9.3.1, AGP 9.0.0 |
| adb (host) | `~/Android/platform-tools` | platform-tools 37.0.3 |
| Debug keystore | `~/Android/debug.keystore` | alias `androiddebugkey` |

## Known gaps / TODO

- Only arm64-v8a is built. For x86_64 (emulator or Waydroid), bootstrap a second Craft root with the x86_64 ABI.
- The APK is about 95 MB. Dependencies come from the MinSizeRel cache, but Dormer itself is a Debug build, and
  kirigami-addons pulls in qtmultimedia. `DORMER_ANDROID_BUILD_TYPE=MinSizeRel` gives a smaller build.
- There are no translations yet. Once `po/` exists, ki18n on Android loads catalogs from the APK assets
  (`ecm_install_po_files_as_qm`/ki18n handle that).
- Tested on a TCL 30 XL (Android 12, arm64): Breeze style, bundled icons and the phone layout (one pane at a time,
  Back key goes up a level) work. `tools/phone-sim.sh` previews the phone layout on the desktop.
- Host adb: system `/usr/bin/adb` (android-tools) is also installed now. Run with `ADB=/usr/bin/adb` so only
  one adb server version is in use.
