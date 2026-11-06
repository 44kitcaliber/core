cmake_minimum_required(VERSION 3.21)
project(SettingsCore VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Qml Network DBus)
qt_standard_project_setup(REQUIRES 6.4)

option(SETTINGSCORE_BUILD_TESTS "Build the SettingsCore QtTest suites" ON)

set(SETTINGSCORE_SCHEMA_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../qml/LerpCore/settings/schema"
    CACHE PATH "Directory containing defaults.json and schema.json")

foreach(file defaults.json schema.json)
    if(NOT EXISTS "${SETTINGSCORE_SCHEMA_DIR}/${file}")
        message(FATAL_ERROR "SettingsCore: missing ${SETTINGSCORE_SCHEMA_DIR}/${file}")
    endif()
endforeach()

file(READ "${SETTINGSCORE_SCHEMA_DIR}/defaults.json" SETTINGSCORE_DEFAULTS_JSON)
file(READ "${SETTINGSCORE_SCHEMA_DIR}/schema.json" SETTINGSCORE_SCHEMA_JSON)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${SETTINGSCORE_SCHEMA_DIR}/defaults.json"
    "${SETTINGSCORE_SCHEMA_DIR}/schema.json")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/EmbeddedData.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/EmbeddedData.h"
    @ONLY)

# Resolve each backing library beside its QML plugin so staged builds work via
# QML_IMPORT_PATH without LD_LIBRARY_PATH.
function(lerp_stage_qml_backing target)
    set_target_properties(${target} ${target}plugin PROPERTIES
        BUILD_RPATH "$ORIGIN"
        INSTALL_RPATH "$ORIGIN"
    )
    add_custom_command(TARGET ${target}plugin POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:${target}>"
            "$<TARGET_FILE_DIR:${target}plugin>/$<TARGET_FILE_NAME:${target}>"
    )
endfunction()

add_library(settings_core STATIC
    src/Defaults.cpp
    src/Defaults.h
    src/Json.cpp
    src/Json.h
    src/Schema.cpp
    src/Schema.h
    src/SettingsMigration.cpp
    src/SettingsMigration.h
    src/SettingsFile.cpp
    src/SettingsFile.h
)
target_include_directories(settings_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_BINARY_DIR}"
)
target_link_libraries(settings_core PUBLIC Qt6::Core)

qt_add_qml_module(settingscore
    URI SettingsCore
    VERSION 1.0
    SOURCES
        src/SettingsStore.cpp
        src/SettingsStore.h
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/qml/SettingsCore"
)
target_link_libraries(settingscore PRIVATE settings_core Qt6::Qml)
lerp_stage_qml_backing(settingscore)

qt_add_qml_module(lerpfiles
    URI LerpFiles
    VERSION 1.0
    SOURCES
        src/FileUtils.cpp
        src/FileUtils.h
        src/PathInfo.cpp
        src/PathInfo.h
        src/Thumbnails.cpp
        src/Thumbnails.h
        src/DesktopFiles.cpp
        src/DesktopFiles.h
        src/XdgDirs.cpp
        src/XdgDirs.h
        src/Trash.cpp
        src/Trash.h
        src/AtomicFile.cpp
        src/AtomicFile.h
        src/ThemeIconCache.cpp
        src/ThemeIconCache.h
        src/IconCache.cpp
        src/IconCache.h
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/qml/LerpFiles"
)
target_include_directories(lerpfiles PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(lerpfiles PRIVATE Qt6::Core Qt6::Gui Qt6::Qml)
lerp_stage_qml_backing(lerpfiles)

# Staged beside LerpFiles so module installation copies it without a second step.
qt_add_executable(lerp-icon-cache
    src/iconcache_main.cpp
    src/FileUtils.cpp
    src/FileUtils.h
    src/ThemeIconCache.cpp
    src/ThemeIconCache.h
)
target_include_directories(lerp-icon-cache PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(lerp-icon-cache PRIVATE Qt6::Core Qt6::Gui)
set_target_properties(lerp-icon-cache PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/qml/LerpFiles"
)
install(TARGETS lerp-icon-cache RUNTIME DESTINATION "qml/LerpFiles")
