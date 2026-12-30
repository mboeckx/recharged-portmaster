# Cross-compile for 64-bit ARM Linux handhelds (RK3326 and its like) with Clang
# and Debian's or Ubuntu's AArch64 GCC libraries (g++-aarch64-linux-gnu).
# MSCHARGED_ARM64_SYSROOT (cache or environment) is a folder with the AArch64
# development files of SDL2, bzip2 and xz: tools/handheld_sysroot.sh makes one.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
if(NOT MSCHARGED_ARM64_SYSROOT AND DEFINED ENV{MSCHARGED_ARM64_SYSROOT})
    set(MSCHARGED_ARM64_SYSROOT "$ENV{MSCHARGED_ARM64_SYSROOT}")
endif()
if(NOT MSCHARGED_ARM64_SYSROOT)
    message(FATAL_ERROR "Set MSCHARGED_ARM64_SYSROOT to the folder tools/handheld_sysroot.sh made")
endif()
set(MSCHARGED_ARM64_SYSROOT "${MSCHARGED_ARM64_SYSROOT}" CACHE PATH "AArch64 development files")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES MSCHARGED_ARM64_SYSROOT)
set(_triple aarch64-linux-gnu)
set(CMAKE_LIBRARY_ARCHITECTURE ${_triple})
set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_C_COMPILER_TARGET ${_triple})
set(CMAKE_CXX_COMPILER_TARGET ${_triple})
set(CMAKE_ASM_COMPILER_TARGET ${_triple})
# The smallest core of these handhelds; every newer 64-bit one runs it too.
set(CMAKE_C_FLAGS_INIT "-march=armv8-a+crc -mtune=cortex-a35")
set(CMAKE_CXX_FLAGS_INIT "-march=armv8-a+crc -mtune=cortex-a35")
# libstdc++ is the handheld's own: the program and the game module share it.
# SDL2's own libraries (Wayland, ALSA...) are the handheld's, not the sysroot's.
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,--allow-shlib-undefined")
set(CMAKE_FIND_ROOT_PATH "${MSCHARGED_ARM64_SYSROOT}" "/usr/${_triple}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_CROSSCOMPILING_EMULATOR qemu-aarch64-static -L "/usr/${_triple}")
