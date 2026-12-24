cmake_minimum_required(VERSION 3.20)
project(RollyMouse LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(ROLLY_FETCH_RAYLIB "Fetch and build raylib 5.5 from source via FetchContent" OFF)
set(RAYLIB_DIR "" CACHE PATH "Path to prebuilt raylib 5.5 root (containing include/ and lib/libraylib.a)")

# --- Locate or fetch raylib 5.5 ---
set(ROLLY_RAYLIB_TARGET "")
if(NOT ROLLY_FETCH_RAYLIB)
    set(_hint_paths "")
    if(RAYLIB_DIR)
        list(APPEND _hint_paths "${RAYLIB_DIR}")
    endif()
    if(DEFINED ENV{RAYLIB_DIR})
        list(APPEND _hint_paths "$ENV{RAYLIB_DIR}")
    endif()
    list(APPEND _hint_paths "${CMAKE_CURRENT_SOURCE_DIR}/third_party/raylib-5.5_linux_amd64")
    list(APPEND _hint_paths "${CMAKE_CURRENT_SOURCE_DIR}/third_party/raylib-5.5_win64_mingw-w64")

    find_file(ROLLY_RAYLIB_STATIC NAMES libraylib.a
        HINTS ${_hint_paths}
        PATH_SUFFIXES lib
        NO_DEFAULT_PATH)
    find_path(ROLLY_RAYLIB_INCLUDE NAMES raylib.h
        HINTS ${_hint_paths}
        PATH_SUFFIXES include
        NO_DEFAULT_PATH)
    if(NOT ROLLY_RAYLIB_STATIC OR NOT ROLLY_RAYLIB_INCLUDE)
        find_file(ROLLY_RAYLIB_STATIC NAMES libraylib.a PATH_SUFFIXES lib)
        find_path(ROLLY_RAYLIB_INCLUDE NAMES raylib.h PATH_SUFFIXES include)
    endif()
endif()

if(ROLLY_FETCH_RAYLIB OR NOT ROLLY_RAYLIB_STATIC OR NOT ROLLY_RAYLIB_INCLUDE)
    message(STATUS "Using FetchContent to build raylib 5.5 from source")
    include(FetchContent)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(raylib
        GIT_REPOSITORY https://github.com/raysan5/raylib.git
        GIT_TAG 5.5
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(raylib)
    set(ROLLY_RAYLIB_TARGET raylib)
else()
    message(STATUS "Using prebuilt raylib static library: ${ROLLY_RAYLIB_STATIC}")
    add_library(raylib_prebuilt STATIC IMPORTED GLOBAL)
    set_target_properties(raylib_prebuilt PROPERTIES
        IMPORTED_LOCATION "${ROLLY_RAYLIB_STATIC}"
        INTERFACE_INCLUDE_DIRECTORIES "${ROLLY_RAYLIB_INCLUDE}")
    set(ROLLY_RAYLIB_TARGET raylib_prebuilt)
endif()

# --- Embed baked_assets PNGs via ld -r -b binary (matching baked_res.cpp symbols) ---
set(ROLLY_BAKED_NAMES
    cheese_face cheese_face_n cheese_band cheese_band_n
    plank plank_n dark_wood rind rind_n
    icons icons_n fur fur_n)

# Determine ld tool matching C compiler prefix (important for MinGW cross compile)
get_filename_component(_cxx_name "${CMAKE_CXX_COMPILER}" NAME)
if(_cxx_name MATCHES "mingw32-g\\+\\+$")
    string(REGEX REPLACE "g\\+\\+$" "ld" ROLLY_LD "${CMAKE_CXX_COMPILER}")
elseif(DEFINED CMAKE_C_COMPILER)
    get_filename_component(_cc_name "${CMAKE_C_COMPILER}" NAME)
    if(_cc_name MATCHES "-gcc$")
        string(REGEX REPLACE "gcc$" "ld" ROLLY_LD "${CMAKE_C_COMPILER}")
    else()
        set(ROLLY_LD ld)
    endif()
else()
    set(ROLLY_LD ld)
endif()

set(ROLLY_RES_OBJS "")
foreach(name IN LISTS ROLLY_BAKED_NAMES)
    set(_out "${CMAKE_CURRENT_BINARY_DIR}/res_${name}${CMAKE_CXX_OUTPUT_EXTENSION}")
    add_custom_command(
        OUTPUT "${_out}"
        COMMAND ${CMAKE_COMMAND} -E chdir "${CMAKE_CURRENT_SOURCE_DIR}"
            "${ROLLY_LD}" -r -b binary "baked_assets/${name}.png" -o "${_out}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/baked_assets/${name}.png"
        COMMENT "Embedding baked_assets/${name}.png"
        VERBATIM)
    list(APPEND ROLLY_RES_OBJS "${_out}")
endforeach()
set_source_files_properties(${ROLLY_RES_OBJS} PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)

set(ROLLY_SOURCES
    src/main.cpp
    src/player.cpp
    src/level.cpp
    src/materials.cpp
    src/textures.cpp
    src/mesh_builder.cpp
    src/audio.cpp
    src/ui.cpp
    src/sys_input.cpp
    src/baked_res.cpp)

if(WIN32 OR MINGW)
    enable_language(RC)
    list(APPEND ROLLY_SOURCES icon.rc)
    add_executable(rolly_mouse WIN32 ${ROLLY_SOURCES} ${ROLLY_RES_OBJS})
    target_link_libraries(rolly_mouse PRIVATE ${ROLLY_RAYLIB_TARGET}
        opengl32 gdi32 winmm imm32 user32 kernel32 shell32)
    if(MINGW)
        target_link_options(rolly_mouse PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
    set_target_properties(rolly_mouse PROPERTIES OUTPUT_NAME "奶酪轮上的小鼠")
else()
    add_executable(rolly_mouse ${ROLLY_SOURCES} ${ROLLY_RES_OBJS})
    target_link_libraries(rolly_mouse PRIVATE ${ROLLY_RAYLIB_TARGET}
        GL m pthread dl rt X11)
endif()

target_include_directories(rolly_mouse PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(rolly_mouse PRIVATE -O2 -Wno-missing-field-initializers)
