cmake_minimum_required(VERSION 3.16)

set(APP_NAME SlayTheSpireCpp)
project(${APP_NAME})

option(BUILD_COCOS_APP "Build the Cocos2d-x desktop application" ON)

set(COCOS2DX_ROOT_PATH "E:/cocos2d-x-4.0" CACHE PATH "Path to Cocos2d-x 4.0 root")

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
endif()

# Headless C++17 test executable
add_executable(spire_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_main.cpp")
target_link_libraries(spire_tests PRIVATE spire_core)
target_compile_features(spire_tests PRIVATE cxx_std_17)
target_compile_definitions(spire_tests PRIVATE SPIRE_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Resources/data")
if(MSVC)
    target_compile_options(spire_tests PRIVATE /utf-8)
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

    if(WINDOWS)
        list(APPEND GAME_HEADER
            proj.win32/main.h
            proj.win32/resource.h
        )
        list(APPEND GAME_SOURCE
            proj.win32/main.cpp
            proj.win32/game.rc
            ${common_res_files}
        )
    endif()

    add_executable(${APP_NAME} ${GAME_HEADER} ${GAME_SOURCE})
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
    if(WINDOWS)
        cocos_copy_target_dll(${APP_NAME})
        add_custom_command(TARGET ${APP_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E echo "Syncing Resources to $<TARGET_FILE_DIR:${APP_NAME}>/Resources"
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${GAME_RES_FOLDER}"
                "$<TARGET_FILE_DIR:${APP_NAME}>/Resources"
        )
    endif()
endif()
