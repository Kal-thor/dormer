# SPDX-License-Identifier: GPL-3.0-or-later
# Craft blueprint for Dormer (local; used by tools/android-build.sh and .github/workflows/windows.yml).
# Build with: craft --options dormer.srcDir=/home/user/dormer dormer && craft --package dormer
import os
import re

import info
import utils
from Blueprints.CraftPackageObject import CraftPackageObject
from CraftCore import CraftCore


class subinfo(info.infoclass):
    def setTargets(self):
        # Source always comes from the local checkout (srcDir option), never from git.
        self.svnTargets["master"] = ""
        self.defaultTarget = "master"
        self.displayName = "Dormer"
        self.description = "Free-form notebooks with sections, pages and ink"

    def setDependencies(self):
        self.buildDependencies["virtual/base"] = None
        self.buildDependencies["kde/frameworks/extra-cmake-modules"] = None
        self.runtimeDependencies["libs/qt/qtbase"] = None
        self.runtimeDependencies["libs/qt/qtdeclarative"] = None
        self.runtimeDependencies["libs/qt/qtsvg"] = None
        self.runtimeDependencies["kde/frameworks/tier1/kirigami"] = None
        self.runtimeDependencies["kde/frameworks/tier1/ki18n"] = None
        self.runtimeDependencies["kde/frameworks/tier1/kcoreaddons"] = None
        self.runtimeDependencies["kde/unreleased/kirigami-addons"] = None
        if CraftCore.compiler.platform.isAndroid:
            self.runtimeDependencies["kde/plasma/qqc2-breeze-style"] = None
        else:
            self.runtimeDependencies["kde/frameworks/tier3/qqc2-desktop-style"] = None
            self.runtimeDependencies["kde/frameworks/tier1/breeze-icons"] = None
            # Look outside Plasma: colour scheme following the system's light/dark mode, Breeze widget style, icons.
            self.runtimeDependencies["kde/frameworks/tier2/kcolorscheme"] = None
            self.runtimeDependencies["kde/frameworks/tier3/kconfigwidgets"] = None
            self.runtimeDependencies["kde/frameworks/tier3/kiconthemes"] = None
            self.runtimeDependencies["kde/plasma/breeze"] = None
            # Optional features (CMake finds them if present): Google Drive sync, spell check,
            # recording and read-aloud.
            self.runtimeDependencies["libs/qt/qtnetworkauth"] = None
            self.runtimeDependencies["qt-libs/qtkeychain"] = None
            self.runtimeDependencies["kde/frameworks/tier1/sonnet"] = None
            self.runtimeDependencies["libs/qt/qtmultimedia"] = None
            self.runtimeDependencies["libs/qt/qtspeech"] = None
            # File printouts: Qt PDF ships inside qtwebengine. Only Qt6Pdf goes into the package (see createPackage).
            self.runtimeDependencies["libs/qt/qtwebengine"] = None
        if CraftCore.compiler.platform.isWindows:
            # icotool, for ecm_add_app_icon (the icon inside dormer.exe)
            self.buildDependencies["dev-utils/icoutils"] = None


class Package(CraftPackageObject.get("kde").pattern):
    def __init__(self, **kwargs):
        super().__init__(**kwargs)
        self.subinfo.options.configure.args += [
            "-DBUILD_TESTING=OFF",
            # qt_add_executable() would also add Qt's own APK step to ALL; it fails because
            # KDECMakeSettings drops the "lib" prefix of modules. The APK comes from
            # ecm_add_android_apk() (create-apk target, run by `craft --package`).
            "-DQT_NO_GLOBAL_APK_TARGET_PART_OF_ALL=ON",
        ]
        # Persistent breeze-icons checkout (cloned by tools/android-build.sh), so
        # kirigami_package_breeze_icons() doesn't re-clone it on every clean build.
        icons = os.path.join(CraftCore.standardDirs.downloadDir(), "breeze-icons")
        if os.path.isdir(icons):
            self.subinfo.options.configure.args += [f"-DBREEZEICONS_DIR={icons}"]

    def createPackage(self):
        self.defines["executable"] = r"bin\dormer.exe"
        self.addExecutableFilter(r"(bin|libexec)/(?!(dormer)).*")
        # Installer and uninstaller icon: the one ecm_add_app_icon built into dormer.exe.
        ico = os.path.join(self.buildDir(), "src", "dormer.ico")
        if os.path.isfile(ico):
            self.defines["icon"] = ico
        # qtwebengine is only here for Qt PDF: leave the browser engine (~200 MB) out.
        web = re.compile(r"webengine|webview|webchannel", re.IGNORECASE)
        self.addBlacklistFilter(lambda fileName, root: utils.regexFileFilter(fileName, root, [web]))
        return super().createPackage()
