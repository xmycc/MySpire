cmake_minimum_required(VERSION 3.16)

set(APP_NAME SlayTheSpireCpp)
project(${APP_NAME})

option(BUILD_COCOS_APP "Build the Cocos2d-x application" ON)
if(ANDROID OR IOS)
    option(BUILD_SPIRE_TESTS "Build headless C++17 tests" OFF)
    option(BUILD_SPIRE_CLI "Build headless pure CLI/TUI executable" OFF)
else()
    option(BUILD_SPIRE_TESTS "Build headless C++17 tests" ON)
    option(BUILD_SPIRE_CLI "Build headless pure CLI/TUI executable" ON)
endif()

if(NOT DEFINED COCOS2DX_ROOT_PATH OR COCOS2DX_ROOT_PATH STREQUAL "")
    if(DEFINED ENV{COCOS2DX_ROOT_PATH} AND NOT "$ENV{COCOS2DX_ROOT_PATH}" STREQUAL "")
        set(COCOS2DX_ROOT_PATH "$ENV{COCOS2DX_ROOT_PATH}" CACHE PATH "Path to Cocos2d-x 4.0 root")
    else()
        set(COCOS2DX_ROOT_PATH "E:/cocos2d-x-4.0" CACHE PATH "Path to Cocos2d-x 4.0 root")
    endif()
endif()

if(XCODE AND NOT DEFINED CMAKE_XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET)
    set(CMAKE_XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET 12.0)
endif()

# Pure C++17 headless Slay the Spire core library (no Cocos2d-x dependency)
file(GLOB_RECURSE SPIRE_CORE_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Classes/core/*.h")
file(GLOB_RECURSE SPIRE_CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Classes/core/*.cpp")

add_library(spire_core STATIC ${SPIRE_CORE_HEADERS} ${SPIRE_CORE_SOURCES})
target_include_directories(spire_core
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Classes"
    PUBLIC "${COCOS2DX_ROOT_PATH}/external"
)
target_compile_features(spire_core PUBLIC cxx_std_17)
if(MSVC)
    target_compile_options(spire_core PUBLIC /utf-8)
    target_compile_definitions(spire_core PUBLIC NOMINMAX _CRT_SECURE_NO_WARNINGS)
endif()
if(WIN32)
    target_link_libraries(spire_core PUBLIC ws2_32 iphlpapi)
elseif(NOT ANDROID)
    find_package(Threads REQUIRED)
    target_link_libraries(spire_core PUBLIC Threads::Threads)
endif()

# Pure C++17 headless CLI/TUI library (shares spire_core, zero Cocos2d-x dependency)
if(BUILD_SPIRE_CLI OR BUILD_SPIRE_TESTS)
    add_library(spire_cli_lib STATIC
        "${CMAKE_CURRENT_SOURCE_DIR}/cli/CliApp.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/cli/CliApp.cpp"
    )
    target_include_directories(spire_cli_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(spire_cli_lib PUBLIC spire_core)
    target_compile_features(spire_cli_lib PUBLIC cxx_std_17)
    if(MSVC)
        target_compile_options(spire_cli_lib PUBLIC /utf-8)
    endif()
endif()

if(BUILD_SPIRE_CLI)
    add_executable(spire_cli "${CMAKE_CURRENT_SOURCE_DIR}/cli/cli_main.cpp")
    target_link_libraries(spire_cli PRIVATE spire_cli_lib)
    target_compile_features(spire_cli PRIVATE cxx_std_17)
    target_compile_definitions(spire_cli PRIVATE SPIRE_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Resources/data")
    if(MSVC)
        target_compile_options(spire_cli PRIVATE /utf-8)
    endif()
endif()

# Headless C++17 test executable
if(BUILD_SPIRE_TESTS)
    add_executable(spire_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_main.cpp")
    target_link_libraries(spire_tests PRIVATE spire_cli_lib spire_core)
    target_compile_features(spire_tests PRIVATE cxx_std_17)
    target_compile_definitions(spire_tests PRIVATE SPIRE_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Resources/data")
    if(MSVC)
        target_compile_options(spire_tests PRIVATE /utf-8)
    endif()
endif()

if(BUILD_COCOS_APP)
    set(BUILD_EDITOR_COCOSTUDIO OFF CACHE BOOL "" FORCE)
    set(BUILD_EDITOR_SPINE OFF CACHE BOOL "" FORCE)
    set(BUILD_EXTENSIONS OFF CACHE BOOL "" FORCE)
    set(BUILD_LUA_LIBS OFF CACHE BOOL "" FORCE)

    if(NOT DEFINED BUILD_ENGINE_DONE)
        set(CMAKE_MODULE_PATH "${COCOS2DX_ROOT_PATH}/cmake/Modules/")
        include(CocosBuildSet)
        add_subdirectory("${COCOS2DX_ROOT_PATH}/cocos" "${ENGINE_BINARY_PATH}/cocos/core")
    endif()

    set(GAME_RES_FOLDER "${CMAKE_CURRENT_SOURCE_DIR}/Resources")
    if(APPLE OR WINDOWS)
        cocos_mark_multi_resources(common_res_files RES_TO "Resources" FOLDERS "${GAME_RES_FOLDER}")
    endif()

    file(GLOB_RECURSE GAME_UI_HEADERS CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/Classes/ui/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/Classes/scenes/*.h"
    )
    file(GLOB_RECURSE GAME_UI_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/Classes/ui/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Classes/scenes/*.cpp"
    )

    set(GAME_HEADER
        Classes/AppDelegate.h
        ${GAME_UI_HEADERS}
    )
    set(GAME_SOURCE
        Classes/AppDelegate.cpp
        ${GAME_UI_SOURCES}
    )

    if(ANDROID)
        # Must match android.app.lib_name in proj.android/app/AndroidManifest.xml
        set(APP_NAME MyGame)
        list(APPEND GAME_SOURCE
            proj.android/app/jni/hellocpp/main.cpp
        )
    elseif(LINUX)
        list(APPEND GAME_SOURCE
            proj.linux/main.cpp
        )
    elseif(WINDOWS)
        list(APPEND GAME_HEADER
            proj.win32/main.h
            proj.win32/resource.h
        )
        list(APPEND GAME_SOURCE
            proj.win32/main.cpp
            proj.win32/game.rc
            ${common_res_files}
        )
    elseif(APPLE)
        if(IOS)
            list(APPEND GAME_HEADER
                proj.ios_mac/ios/AppController.h
                proj.ios_mac/ios/RootViewController.h
            )
            set(APP_UI_RES
                proj.ios_mac/ios/LaunchScreen.storyboard
                proj.ios_mac/ios/LaunchScreenBackground.png
                proj.ios_mac/ios/Images.xcassets
            )
            list(APPEND GAME_SOURCE
                proj.ios_mac/ios/main.m
                proj.ios_mac/ios/AppController.mm
                proj.ios_mac/ios/RootViewController.mm
                proj.ios_mac/ios/Prefix.pch
                ${APP_UI_RES}
            )
        elseif(MACOSX)
            set(APP_UI_RES
                proj.ios_mac/mac/Icon.icns
                proj.ios_mac/mac/Info.plist
            )
            list(APPEND GAME_SOURCE
                proj.ios_mac/mac/main.cpp
                proj.ios_mac/mac/Prefix.pch
                ${APP_UI_RES}
            )
        endif()
        list(APPEND GAME_SOURCE ${common_res_files})
    endif()

    if(ANDROID)
        add_library(${APP_NAME} SHARED ${GAME_HEADER} ${GAME_SOURCE})
        add_subdirectory("${COCOS2DX_ROOT_PATH}/cocos/platform/android" "${ENGINE_BINARY_PATH}/cocos/platform")
        target_compile_definitions(cpp_android_spec PRIVATE ANDROID USE_FILE32API)
        target_link_libraries(${APP_NAME} PRIVATE -Wl,--whole-archive cpp_android_spec -Wl,--no-whole-archive)
    else()
        add_executable(${APP_NAME} ${GAME_HEADER} ${GAME_SOURCE})
    endif()

    target_link_libraries(${APP_NAME} PRIVATE spire_core cocos2d)
    target_include_directories(${APP_NAME}
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Classes"
        PRIVATE "${COCOS2DX_ROOT_PATH}/cocos/audio/include/"
    )
    target_compile_features(${APP_NAME} PRIVATE cxx_std_17)

    if(MSVC)
        target_compile_options(${APP_NAME} PRIVATE /utf-8)
        target_compile_definitions(${APP_NAME} PRIVATE NOMINMAX _HAS_AUTO_PTR_ETC=1)
        target_link_libraries(${APP_NAME} PRIVATE legacy_stdio_definitions)
        target_link_options(${APP_NAME} PRIVATE /SAFESEH:NO)
    endif()

    setup_cocos_app_config(${APP_NAME})
    if(APPLE)
        set_target_properties(${APP_NAME} PROPERTIES RESOURCE "${APP_UI_RES}")
        if(MACOSX)
            set_xcode_property(${APP_NAME} INFOPLIST_FILE "${CMAKE_CURRENT_SOURCE_DIR}/proj.ios_mac/mac/Info.plist")
        elseif(IOS)
            set_xcode_property(${APP_NAME} INFOPLIST_FILE "${CMAKE_CURRENT_SOURCE_DIR}/proj.ios_mac/ios/Info.plist")
            set_xcode_property(${APP_NAME} ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon")
        endif()
    elseif(WINDOWS)
        cocos_copy_target_dll(${APP_NAME})
        add_custom_command(TARGET ${APP_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E echo "Syncing Resources to $<TARGET_FILE_DIR:${APP_NAME}>/Resources"
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${GAME_RES_FOLDER}"
                "$<TARGET_FILE_DIR:${APP_NAME}>/Resources"
        )
    elseif(LINUX)
        cocos_get_resource_path(APP_RES_DIR ${APP_NAME})
        cocos_copy_target_res(${APP_NAME} LINK_TO ${APP_RES_DIR} FOLDERS ${GAME_RES_FOLDER})
    endif()
endif()
