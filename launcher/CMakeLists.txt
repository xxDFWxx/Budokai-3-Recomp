# Budokai 3 (Recomp) launcher: installer and start screen (Beta 1).
#   cmake -S launcher -B build-launcher -G Ninja -DCMAKE_BUILD_TYPE=Release
#   ninja -C build-launcher            -> budokai3-launcher, b3launcher_tests
# raylib: -DB3L_RAYLIB_DIR=/path/to/raylib (a local checkout), else fetched from GitHub at a fixed tag.
cmake_minimum_required(VERSION 3.20)
project(budokai3_launcher CXX C)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(B3L_BUILD_APP "Build the window app (needs raylib)" ON)
option(B3L_BUILD_TESTS "Build the core tests" ON)

add_library(b3core STATIC
    src/core/util.cpp src/core/sha256.cpp src/core/disc.cpp src/core/system.cpp src/core/config.cpp
    src/core/proc.cpp src/core/engine.cpp src/core/json.cpp src/core/update.cpp src/core/saves.cpp
    src/core/steam.cpp src/core/shortcuts.cpp src/core/storage.cpp
    src/core/mods.cpp)
target_include_directories(b3core PUBLIC src)
target_compile_options(b3core PRIVATE -Wall -Wextra)

if(B3L_BUILD_TESTS)
    add_executable(b3launcher_tests tests/test_core.cpp)
    target_link_libraries(b3launcher_tests PRIVATE b3core)
    target_compile_definitions(b3launcher_tests PRIVATE B3L_REPO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/..")  # test_update_dates runs its install-engine.sh
endif()

if(B3L_BUILD_APP)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
    set(CUSTOMIZE_BUILD OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)  # X11 (Xwayland under gamescope and Plasma); GLFW loads X11 and GL at run time
    if(B3L_RAYLIB_DIR)
        add_subdirectory(${B3L_RAYLIB_DIR} raylib EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(raylib GIT_REPOSITORY https://github.com/raysan5/raylib.git GIT_TAG 5.5 GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(raylib)
    endif()
    add_executable(budokai3-launcher src/main.cpp src/ui/ui.cpp src/ui/app.cpp)
    target_link_libraries(budokai3-launcher PRIVATE b3core raylib)
    target_compile_options(budokai3-launcher PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
    # Static C++ runtime: the program runs on SteamOS without a container.
    target_link_options(budokai3-launcher PRIVATE -static-libstdc++ -static-libgcc)
endif()
