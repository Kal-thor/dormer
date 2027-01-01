# Core sources: Qt-only, no KDE, no D-Bus, so they build on Linux, Windows and Android.
set(DORMER_CORE_SOURCES
    core/ulid.cpp core/ulid.h
    core/storage.cpp core/storage.h
    core/library.cpp core/library.h
    core/pagedocument.cpp core/pagedocument.h
    core/searchindex.cpp core/searchindex.h
    core/pagehistory.cpp core/pagehistory.h
    core/syncmerge.cpp core/syncmerge.h
    core/cloudsync.cpp core/cloudsync.h
    core/tags.cpp core/tags.h
    core/templates.cpp core/templates.h
    core/fuzzy.cpp core/fuzzy.h
    ui/fuzzymatcher.cpp ui/fuzzymatcher.h
    core/links.cpp core/links.h
    core/styledtext.cpp core/styledtext.h
    core/printout.cpp core/printout.h
    core/inkstyle.cpp core/inkstyle.h
    core/inktiles.cpp core/inktiles.h
    core/inkshape.cpp core/inkshape.h
    core/onenoteimport.cpp core/onenoteimport.h
    core/nodelistmodel.cpp core/nodelistmodel.h
)

qt_add_executable(dormer main.cpp ui/iconprovider.h)

# Generate original palette-aware artwork on the host, including for cross builds.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(icon_generator "${CMAKE_SOURCE_DIR}/tools/ui-icons.py")
set(icon_dir "${CMAKE_CURRENT_BINARY_DIR}/ui-icons")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${icon_generator}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${icon_generator}" "${icon_dir}"
                COMMAND_ERROR_IS_FATAL ANY)
file(GLOB_RECURSE ui_icons "${icon_dir}/*.svg")
qt_add_resources(dormer "dormer_ui" PREFIX "/ui-icons" BASE "${icon_dir}" FILES ${ui_icons})
if(BUILD_TESTING)
    add_executable(tst_iconaccent ../tests/tst_iconaccent.cpp ui/iconprovider.h)
    target_link_libraries(tst_iconaccent PRIVATE Qt6::Quick Qt6::Test)
    file(GLOB_RECURSE icon_samples "${icon_dir}/search.svg")
    qt_add_resources(tst_iconaccent "samples" PREFIX "/ui-icons" BASE "${icon_dir}" FILES ${icon_samples})
    add_test(NAME iconaccent COMMAND tst_iconaccent)
    set_tests_properties(iconaccent PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_test(NAME ui_icons COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/check-icons.py" "${icon_dir}")
endif()

set_source_files_properties(qml/Icons.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(dormer
    URI Dormer
    VERSION 1.0
    QML_FILES
        qml/Icons.qml
        qml/Main.qml
        qml/Sidebar.qml
        qml/PageCanvas.qml
        qml/TextBox.qml
        qml/MiniFormatBar.qml
        qml/ImageBox.qml
        qml/TableBox.qml
        qml/TablePicker.qml
        qml/SearchPopup.qml
        qml/FindBar.qml
        qml/CollapsedRail.qml
        qml/NotebookTree.qml
        qml/HistoryPanel.qml
        qml/TagsPanel.qml
        qml/LinksPanel.qml
        qml/ColorSplitButton.qml
        qml/FontButton.qml
        qml/RibbonCombo.qml
        qml/SizeButton.qml
        qml/TagsDialog.qml
        qml/TemplatePicker.qml
        qml/TemplatePreview.qml
        qml/DailyCalendar.qml
        qml/QuickSwitcher.qml
        qml/TidyDialog.qml
        qml/HistoryTimeline.qml
        qml/NavList.qml
        qml/SectionTabs.qml
        qml/FormatBar.qml
        qml/SettingsPage.qml
        qml/SyncSettings.qml
        qml/NotebookPicker.qml
        qml/PenEditor.qml
        qml/EraserEditor.qml
        qml/RecorderBar.qml
    SOURCES
        ${DORMER_CORE_SOURCES}
        ui/textbridge.cpp ui/textbridge.h
        ui/textformatter.cpp ui/textformatter.h
        ui/fontcatalog.cpp ui/fontcatalog.h
        ui/pagepattern.cpp ui/pagepattern.h
        ui/inkcanvas.cpp ui/inkcanvas.h
        ui/penicon.cpp ui/penicon.h
        ui/findhighlighter.cpp ui/findhighlighter.h
        ui/linkhelper.cpp ui/linkhelper.h
        ui/spelling.cpp ui/spelling.h
        ui/platform.cpp ui/platform.h
        ui/media.cpp ui/media.h
        ui/synccontroller.cpp ui/synccontroller.h
)

target_include_directories(dormer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_CURRENT_SOURCE_DIR}/ui)
target_compile_definitions(dormer PRIVATE DORMER_APP_ID="${DORMER_APP_ID}" DORMER_VERSION="${PROJECT_VERSION}")
target_link_libraries(dormer PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Sql
    KF6::I18n KF6::CoreAddons KF6::I18nQml
)
# File printouts (optional: Qt PDF renders the pages)
find_package(Qt6 QUIET COMPONENTS Pdf)
if(TARGET Qt6::Pdf)
    target_link_libraries(dormer PRIVATE Qt6::Pdf)
    target_compile_definitions(dormer PRIVATE HAVE_QTPDF)
endif()
# Desktop look outside Plasma (optional; Windows needs them): colour scheme that follows the system's light/dark
# setting, the Breeze widget style, and the bundled Breeze icons.
if(NOT ANDROID)
    find_package(KF6 ${KF_MIN_VERSION} QUIET COMPONENTS ColorScheme ConfigWidgets IconThemes)
    if(TARGET KF6::ColorScheme)
        target_sources(dormer PRIVATE ui/apptheme.cpp ui/apptheme.h)
        target_link_libraries(dormer PRIVATE KF6::ColorScheme)
        target_compile_definitions(dormer PRIVATE HAVE_KCOLORSCHEME)
    endif()
    if(TARGET KF6::ConfigWidgets)
        target_link_libraries(dormer PRIVATE KF6::ConfigWidgets)
        target_compile_definitions(dormer PRIVATE HAVE_KSTYLEMANAGER)
    endif()
    if(TARGET KF6::IconThemes)
        target_link_libraries(dormer PRIVATE KF6::IconThemes)
        target_compile_definitions(dormer PRIVATE HAVE_KICONTHEME)
    endif()
endif()
# Spell checking (optional: without Sonnet the Spelling singleton just reports itself unavailable)
find_package(KF6Sonnet QUIET)
if(KF6Sonnet_FOUND)
    target_link_libraries(dormer PRIVATE KF6::SonnetCore)
    target_compile_definitions(dormer PRIVATE HAVE_SONNET)
endif()
# Recording and read-aloud (optional: without them Recorder / ReadAloud report themselves unavailable)
find_package(Qt6 QUIET COMPONENTS Multimedia TextToSpeech)
if(TARGET Qt6::Multimedia)
    target_link_libraries(dormer PRIVATE Qt6::Multimedia)
    target_compile_definitions(dormer PRIVATE HAVE_MULTIMEDIA)
endif()
if(TARGET Qt6::TextToSpeech)
    target_link_libraries(dormer PRIVATE Qt6::TextToSpeech)
    target_compile_definitions(dormer PRIVATE HAVE_TTS)
endif()

# Built-in cloud sync (optional: Google sign-in needs Qt Network Authorization, tokens go to the OS keychain).
find_package(Qt6 QUIET COMPONENTS Network NetworkAuth)
find_package(Qt6Keychain QUIET)
if(TARGET Qt6::NetworkAuth AND TARGET Qt6Keychain::Qt6Keychain)
    target_sources(dormer PRIVATE core/googledrive.cpp core/googledrive.h)
    target_link_libraries(dormer PRIVATE Qt6::Network Qt6::NetworkAuth Qt6Keychain::Qt6Keychain)
    target_compile_definitions(dormer PRIVATE HAVE_CLOUDSYNC)
    message(STATUS "Cloud sync: Google Drive enabled")
else()
    message(STATUS "Cloud sync: Qt NetworkAuth or QtKeychain not found, Google Drive sync is not built")
endif()
# Google OAuth client of the "Desktop app" type. The id is public; the secret is not kept in git: pass it in the
# environment (DORMER_GOOGLE_CLIENT_SECRET) or as a command that prints it (DORMER_GOOGLE_CLIENT_SECRET_COMMAND, run at
# every configure). Builds without one show sign-in as unavailable.
set(DORMER_GOOGLE_CLIENT_ID "699621834675-uurqg5i1rvl2r74imj2hpf47mko8eujh.apps.googleusercontent.com" CACHE STRING "Google OAuth client id")
set(DORMER_GOOGLE_CLIENT_SECRET_COMMAND "" CACHE STRING "Command printing the Google OAuth client secret")
set(_google_secret "$ENV{DORMER_GOOGLE_CLIENT_SECRET}")
if(NOT _google_secret AND DORMER_GOOGLE_CLIENT_SECRET_COMMAND)
    separate_arguments(_secret_cmd UNIX_COMMAND "${DORMER_GOOGLE_CLIENT_SECRET_COMMAND}")
    execute_process(COMMAND ${_secret_cmd} OUTPUT_VARIABLE _google_secret OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
string(STRIP "${_google_secret}" _google_secret)
if(NOT _google_secret)
    set(DORMER_GOOGLE_CLIENT_ID_USED "")
    message(STATUS "Cloud sync: no Google client secret given, sign-in will be unavailable")
else()
    set(DORMER_GOOGLE_CLIENT_ID_USED "${DORMER_GOOGLE_CLIENT_ID}")
endif()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/dormer-google.h"
     CONTENT "// generated by CMake: never commit\n#define DORMER_GOOGLE_CLIENT_ID \"@DORMER_GOOGLE_CLIENT_ID_USED@\"\n#define DORMER_GOOGLE_CLIENT_SECRET \"@_google_secret@\"\n"
     @ONLY)
target_include_directories(dormer PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# App icon: themed install on Linux, plus a resource copy for Windows/Android window icons.
qt_add_resources(dormer "appicon" PREFIX "/icons" BASE "${CMAKE_SOURCE_DIR}/data/icons"
    FILES "${CMAKE_SOURCE_DIR}/data/icons/${DORMER_APP_ID}.svg")
install(FILES
    ${CMAKE_SOURCE_DIR}/data/icons/${DORMER_APP_ID}.svg
    ${CMAKE_SOURCE_DIR}/data/icons/${DORMER_APP_ID}-stone-cracked.svg
    ${CMAKE_SOURCE_DIR}/data/icons/${DORMER_APP_ID}-obsidian.svg
    ${CMAKE_SOURCE_DIR}/data/icons/${DORMER_APP_ID}-obsidian-cracked.svg
    DESTINATION ${KDE_INSTALL_FULL_ICONDIR}/hicolor/scalable/apps COMPONENT DormerIcons)

# Windows: the icon embedded in dormer.exe (Explorer, taskbar, Start menu; the installer uses the .ico too).
# PNGs rendered by tools/windows-icons.sh; ecm_add_app_icon needs icotool (icoutils) and writes dormer.ico here.
if(WIN32)
    include(ECMAddAppIcon)
    file(GLOB _win_icons "${CMAKE_SOURCE_DIR}/data/icons/windows/*-dormer.png")
    ecm_add_app_icon(dormer ICONS ${_win_icons} OUTFILE_BASENAME dormer)
endif()

install(TARGETS dormer ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
configure_file(${DORMER_APP_ID}.desktop.in ${CMAKE_CURRENT_BINARY_DIR}/${DORMER_APP_ID}.desktop @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${DORMER_APP_ID}.desktop DESTINATION ${KDE_INSTALL_APPDIR})

# OneNote import converter (importer/, Rust). Optional: built when cargo is found, placed next to the app binary.
option(DORMER_ONENOTE_IMPORT "Build the OneNote import converter (needs Rust/cargo)" ON)
if(DORMER_ONENOTE_IMPORT AND NOT ANDROID)
    find_program(CARGO_EXECUTABLE cargo HINTS "$ENV{HOME}/.cargo/bin" "$ENV{USERPROFILE}/.cargo/bin")
    if(CARGO_EXECUTABLE)
        set(_imp_target_dir "${CMAKE_BINARY_DIR}/importer-target")
        set(_imp_bin "${_imp_target_dir}/release/dormer-import${CMAKE_EXECUTABLE_SUFFIX}")
        file(GLOB_RECURSE _imp_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/importer/src/*.rs")
        add_custom_command(
            OUTPUT "${_imp_bin}"
            COMMAND ${CMAKE_COMMAND} -E env CARGO_TARGET_DIR=${_imp_target_dir}
                    ${CARGO_EXECUTABLE} build --release --quiet --manifest-path ${CMAKE_SOURCE_DIR}/importer/Cargo.toml
            DEPENDS ${_imp_sources} "${CMAKE_SOURCE_DIR}/importer/Cargo.toml"
            COMMENT "Building dormer-import (Rust)"
            USES_TERMINAL VERBATIM)
        add_custom_target(dormer-import ALL
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_imp_bin}" "$<TARGET_FILE_DIR:dormer>/"
            DEPENDS "${_imp_bin}")
        install(PROGRAMS "${_imp_bin}" DESTINATION ${KDE_INSTALL_BINDIR})
        message(STATUS "OneNote import: enabled (${CARGO_EXECUTABLE})")
    else()
        message(STATUS "OneNote import: cargo not found, the converter is not built")
    endif()
endif()

# Android packaging (see android/README.md and tools/android-build.sh). No effect on desktop builds.
if(ANDROID)
    include(ECMAddAndroidApk)
    find_package(KF6KirigamiAddons 1.0 REQUIRED)
    # QtAndroidPrivate (storage permission on Android 9-10); private Qt modules must be asked for by name
    find_package(Qt6 REQUIRED COMPONENTS CorePrivate)
    target_link_libraries(dormer PRIVATE KF6::Kirigami Qt6::CorePrivate)
    # Icons used by the QML (regenerated by tools/android-build.sh) are bundled into the APK.
    include(${CMAKE_SOURCE_DIR}/android/breeze-icons.cmake)
    kirigami_package_breeze_icons(ICONS ${KIRIGAMI_ADDONS_ICONS} ${DORMER_ANDROID_ICONS})
    ecm_add_android_apk(dormer ANDROID_DIR ${CMAKE_SOURCE_DIR}/android/package)
endif()
