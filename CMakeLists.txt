cmake_minimum_required(VERSION 3.25)
project(dormer VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(QT_MIN_VERSION 6.8)
set(KF_MIN_VERSION 6.10)

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(ECMQmlModule)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Widgets Sql Test)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS Kirigami I18n CoreAddons)
# QML-only runtime dependency (FormCard settings page)
find_package(KF6KirigamiAddons 1.0 QUIET)
set_package_properties(KF6KirigamiAddons PROPERTIES TYPE RUNTIME DESCRIPTION "FormCard settings page")
include(FeatureSummary)

qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

set(DORMER_APP_ID "io.github.kal_thor.dormer")

add_subdirectory(src)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
