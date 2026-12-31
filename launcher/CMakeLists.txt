cmake_minimum_required(VERSION 3.16)
project(SecondDeskLauncher VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SECONDDESK_BUILD_WIN32_GUI "Build the native Windows SecondDeskLauncher GUI (Windows only)" ON)

add_library(seconddesk_launcher_core STATIC
    src/core/away_access.cpp
    src/core/computer_store.cpp
    src/core/host_sharing_config.cpp
    src/core/hotkey_manager.cpp
    src/core/ini.cpp
    src/core/launcher_config.cpp
    src/core/png_writer.cpp
    src/core/profile_manager.cpp
    src/core/service_session.cpp
    src/core/sunshine_controller.cpp
    src/core/ui_layout_check.cpp
)

target_include_directories(seconddesk_launcher_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_features(seconddesk_launcher_core PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(seconddesk_launcher_core PRIVATE /W4 /permissive- /utf-8 /EHsc)
else()
    target_compile_options(seconddesk_launcher_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

if(WIN32 AND SECONDDESK_BUILD_WIN32_GUI)
    add_executable(SecondDeskLauncher WIN32
        src/win32/main.cpp
        src/win32/win32_process.cpp
        src/win32/win32_sunshine.cpp
        src/win32/win32_tailscale.cpp
        src/win32/win32_theme.cpp
        src/win32/win32_ui.cpp
        src/win32/win32_ui_test.cpp
        src/win32/win32_util.cpp
        src/win32/win32_views_computers.cpp
        src/win32/win32_views_settings.cpp
        src/win32/win32_views_thispc.cpp
        src/win32/SecondDeskLauncher.rc
    )
    target_include_directories(SecondDeskLauncher PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/win32"
    )
    target_compile_definitions(SecondDeskLauncher PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )
    if(MSVC)
        target_compile_options(SecondDeskLauncher PRIVATE /W4 /permissive- /utf-8 /EHsc)
        target_link_options(SecondDeskLauncher PRIVATE /MANIFEST:NO)
    endif()
    target_link_libraries(SecondDeskLauncher PRIVATE
        seconddesk_launcher_core
        advapi32
        bcrypt
        comctl32
        comdlg32
        dwmapi
        gdi32
        ole32
        shell32
        shlwapi
        user32
        uxtheme
        winhttp
    )
    if(MINGW)
        target_link_options(SecondDeskLauncher PRIVATE -municode)
    endif()
    set_target_properties(SecondDeskLauncher PROPERTIES
        OUTPUT_NAME "SecondDeskLauncher"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin"
    )
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(test_launcher_core tests/test_launcher_core.cpp)
    target_link_libraries(test_launcher_core PRIVATE seconddesk_launcher_core)
    if(MSVC)
        target_compile_options(test_launcher_core PRIVATE /W4 /permissive- /utf-8 /EHsc)
    else()
        target_compile_options(test_launcher_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    set_target_properties(test_launcher_core PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin"
    )
    add_test(NAME launcher_core_tests COMMAND test_launcher_core)
endif()
