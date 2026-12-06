# MedReminder desktop simulator (macOS, SDL2). See firmware/SIM.md.
#   cmake -S sim -B build/sim && cmake --build build/sim -j     (from firmware/)
cmake_minimum_required(VERSION 3.16)
project(medreminder_sim C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(SIM_DIR ${CMAKE_CURRENT_LIST_DIR})
set(FW_DIR ${SIM_DIR}/..)

find_package(SDL2 REQUIRED CONFIG)

# LVGL: exactly the firmware's version (boards/c6_round/dependencies.lock)
include(FetchContent)
FetchContent_Declare(lvgl
    GIT_REPOSITORY https://github.com/lvgl/lvgl.git
    GIT_TAG v9.5.0
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR fetch-only)   # populate only; added below once lv_conf.h exists
set(LV_BUILD_CONF_PATH ${SIM_DIR}/lv_conf.h CACHE PATH "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(lvgl)

if(NOT EXISTS ${SIM_DIR}/lv_conf.h)
    message(FATAL_ERROR "sim/lv_conf.h is missing. LVGL is fetched now; generate it (from firmware/):\n"
        "  python3 -m venv build/sim/venv && build/sim/venv/bin/pip install kconfiglib\n"
        "  build/sim/venv/bin/python sim/tools/gen_lv_conf.py\n"
        "then run cmake again.")
endif()
add_subdirectory(${lvgl_SOURCE_DIR} ${lvgl_BINARY_DIR})

# LVGL's SDL driver includes <SDL2/SDL.h>: needs the include root, not just .../SDL2
get_target_property(_sdl_inc SDL2::SDL2 INTERFACE_INCLUDE_DIRECTORIES)
foreach(_d ${_sdl_inc})
    get_filename_component(_p ${_d} DIRECTORY)
    list(APPEND SDL_ROOT_INCS ${_p})
endforeach()
target_include_directories(lvgl PUBLIC ${SDL_ROOT_INCS})
target_link_libraries(lvgl PUBLIC SDL2::SDL2)

# Firmware version, as main/CMakeLists.txt gets it: PROJECT_VER / PROJECT_VER_NUMBER from the
# firmware's CMakeLists.txt, git describe into build_info.h (tools/build_info.cmake, every build)
file(READ ${FW_DIR}/CMakeLists.txt _fw_cmake)
string(REGEX MATCH "set\\(PROJECT_VER \"([^\"]+)\"\\)" _m "${_fw_cmake}")
set(SIM_PROJECT_VER ${CMAKE_MATCH_1})
string(REGEX MATCH "set\\(PROJECT_VER_NUMBER ([0-9]+)\\)" _m "${_fw_cmake}")
set(SIM_PROJECT_VER_NUMBER ${CMAKE_MATCH_1})
if(NOT SIM_PROJECT_VER OR NOT SIM_PROJECT_VER_NUMBER)
    message(FATAL_ERROR "PROJECT_VER / PROJECT_VER_NUMBER not found in firmware/CMakeLists.txt")
endif()
set(BUILD_INFO_DIR ${CMAKE_CURRENT_BINARY_DIR}/build_info)
add_custom_target(sim_build_info ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory ${BUILD_INFO_DIR}
    COMMAND ${CMAKE_COMMAND} -DREPO=${FW_DIR} -DOUT=${BUILD_INFO_DIR}/build_info.h
            -P ${FW_DIR}/tools/build_info.cmake
    BYPRODUCTS ${BUILD_INFO_DIR}/build_info.h)

option(SIM_DOSE_TEST "Test dose schedule (CONFIG_MEDREMINDER_DOSE_TEST)" OFF)

# main/ sources, compiled unchanged (SIM.md "Scope"). Matter, Thread, audio, IMU, node sync and
# the UART link are replaced by sim/stubs/.
set(MAIN_DIR ${FW_DIR}/main)
file(GLOB MAIN_UI ${MAIN_DIR}/ui*.c)
file(GLOB MAIN_ASSETS ${MAIN_DIR}/fonts/*.c ${MAIN_DIR}/icons/*.c ${MAIN_DIR}/images/*.c)
set(MAIN_SRCS ${MAIN_UI} ${MAIN_ASSETS}
    ${MAIN_DIR}/doses.c ${MAIN_DIR}/dose_colors.c ${MAIN_DIR}/fw_version.c)
file(GLOB SIM_STUBS ${SIM_DIR}/stubs/*.c)

# Warnings as the firmware's IDF build sets them
set(SIM_WARN -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare)
# The fake wall clock: time() is sim_time() in main/ (sim/shim/sim_time.h)
set_source_files_properties(${MAIN_SRCS} PROPERTIES
    COMPILE_OPTIONS "-include;${SIM_DIR}/shim/sim_time.h")
# fw_version.c:27 `BUILD_GIT_DESC + n` skips the tag on purpose; clang-only warning (GCC, the
# firmware's compiler, has none). Silenced here, main/ stays unchanged.
set_source_files_properties(${MAIN_DIR}/fw_version.c PROPERTIES
    COMPILE_OPTIONS "-include;${SIM_DIR}/shim/sim_time.h;-Wno-string-plus-int")

# One executable per layout
foreach(layout round rect)
    string(TOUPPER ${layout} LAYOUT)
    add_executable(sim_${layout} ${SIM_DIR}/sim_main.c ${MAIN_SRCS} ${SIM_STUBS})
    add_dependencies(sim_${layout} sim_build_info)
    # shim/ first: fake IDF headers win over anything else on the path
    target_include_directories(sim_${layout} BEFORE PRIVATE ${SIM_DIR}/shim)
    target_include_directories(sim_${layout} PRIVATE ${MAIN_DIR} ${SIM_DIR}/stubs ${BUILD_INFO_DIR})
    target_compile_definitions(sim_${layout} PRIVATE SIM_LAYOUT_${LAYOUT}
        SIM_PROJECT_VER="${SIM_PROJECT_VER}" FW_VERSION_NUMBER=${SIM_PROJECT_VER_NUMBER})
    if(SIM_DOSE_TEST)
        target_compile_definitions(sim_${layout} PRIVATE SIM_DOSE_TEST)
    endif()
    target_compile_options(sim_${layout} PRIVATE ${SIM_WARN})
    target_link_libraries(sim_${layout} PRIVATE lvgl pthread z)
endforeach()
