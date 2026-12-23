cmake_minimum_required(VERSION 3.18)
project(playos-sample-gl-wsi C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(PLAYOS_GL_API "gles3" CACHE STRING "GL API: gles3 or gl46")
set_property(CACHE PLAYOS_GL_API PROPERTY STRINGS gles3 gl46)
if(NOT PLAYOS_GL_API MATCHES "^(gles3|gl46)$")
    message(FATAL_ERROR "PLAYOS_GL_API must be 'gles3' or 'gl46' (got '${PLAYOS_GL_API}')")
endif()

set(PLAYOS_PLATFORM_API_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../../playos-platform-api"
    CACHE PATH "Path to playos-platform-api source tree")
find_path(PLAYOS_INCLUDE_DIR playos/playos.h
    HINTS "${PLAYOS_PLATFORM_API_DIR}/include"
          "${PLAYOS_PLATFORM_API_DIR}/install/include"
    REQUIRED)
find_library(PLAYOS_LIB playos
    HINTS "${PLAYOS_PLATFORM_API_DIR}/build"
          "${PLAYOS_PLATFORM_API_DIR}/install/lib"
    REQUIRED)

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
endif()
set(WAYLAND_PROTOCOLS_DIR "${WAYLAND_PROTOCOLS_DIR}" CACHE PATH "wayland-protocols data dir")
set(XDG_SHELL_XML "${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml")
if(NOT EXISTS "${XDG_SHELL_XML}")
    find_file(XDG_SHELL_XML NAMES xdg-shell.xml
        PATHS /usr/share/wayland-protocols/stable/xdg-shell)
endif()
if(NOT EXISTS "${XDG_SHELL_XML}")
    message(FATAL_ERROR "xdg-shell.xml not found; set WAYLAND_PROTOCOLS_DIR")
endif()
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)

set(GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/gen")
file(MAKE_DIRECTORY "${GEN_DIR}")
add_custom_command(
    OUTPUT "${GEN_DIR}/xdg-shell-client-protocol.h" "${GEN_DIR}/xdg-shell-protocol.c"
    COMMAND "${WAYLAND_SCANNER}" client-header "${XDG_SHELL_XML}" "${GEN_DIR}/xdg-shell-client-protocol.h"
    COMMAND "${WAYLAND_SCANNER}" private-code "${XDG_SHELL_XML}" "${GEN_DIR}/xdg-shell-protocol.c"
    DEPENDS "${XDG_SHELL_XML}"
    COMMENT "Generating xdg-shell client protocol")
add_custom_target(gl-wsi-protocols DEPENDS
    "${GEN_DIR}/xdg-shell-client-protocol.h" "${GEN_DIR}/xdg-shell-protocol.c")

find_library(EGL_LIB EGL REQUIRED)
find_library(WAYLAND_CLIENT_LIB wayland-client REQUIRED)
find_library(WAYLAND_EGL_LIB wayland-egl REQUIRED)
if(PLAYOS_GL_API STREQUAL "gl46")
    find_library(GL_LIB GL REQUIRED)
    set(GL_LIB_SUFFIX "gl")
else()
    find_library(GLESV2_LIB GLESv2 REQUIRED)
    set(GL_LIB_SUFFIX "gl")
endif()

set(SAMPLE_DEFS "")
set(SAMPLE_INCLUDES ${PLAYOS_INCLUDE_DIR})
if(PLAYOS_GL_API STREQUAL "gl46")
    list(APPEND SAMPLE_DEFS PLAYOS_GL_API_GL46=1)
    list(APPEND SAMPLE_LIBS ${GL_LIB})
else()
    list(APPEND SAMPLE_LIBS ${GLESV2_LIB})
endif()
list(APPEND SAMPLE_LIBS ${EGL_LIB} ${WAYLAND_CLIENT_LIB} ${WAYLAND_EGL_LIB} ${PLAYOS_LIB} m)

add_executable(game src/main.c "${GEN_DIR}/xdg-shell-protocol.c")
add_dependencies(game gl-wsi-protocols)
target_include_directories(game PRIVATE ${SAMPLE_INCLUDES} "${GEN_DIR}")
target_compile_definitions(game PRIVATE ${SAMPLE_DEFS})
target_compile_options(game PRIVATE -Wall -Wextra)
target_link_libraries(game PRIVATE ${SAMPLE_LIBS})

# Sprint 64: optional header-only frame telemetry when the exported SDK has it
if(DEFINED ENV{PLAYOS_SDK} AND EXISTS "$ENV{PLAYOS_SDK}/include/playos_perf.h")
    target_include_directories(game PRIVATE "$ENV{PLAYOS_SDK}/include")
    target_compile_definitions(game PRIVATE PLAYOS_HAVE_PERF=1)
endif()
set_target_properties(game PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
