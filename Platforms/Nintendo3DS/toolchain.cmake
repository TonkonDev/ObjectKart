# Standalone Nintendo 3DS toolchain for devkitARM.
# Usage:
#   cmake -S . -B Build3DS -G "MinGW Makefiles" \
#     -DCMAKE_TOOLCHAIN_FILE=Platforms/Nintendo3DS/toolchain.cmake
set(CMAKE_SYSTEM_NAME Nintendo3DS)
set(CMAKE_SYSTEM_PROCESSOR armv6k)

if(NOT DEFINED DEVKITPRO)
    if(DEFINED ENV{DEVKITPRO})
        set(DEVKITPRO "$ENV{DEVKITPRO}")
    else()
        set(DEVKITPRO "C:/devkitPro")
    endif()
endif()
file(TO_CMAKE_PATH "${DEVKITPRO}" DEVKITPRO)
set(DEVKITARM "${DEVKITPRO}/devkitARM")

set(CMAKE_C_COMPILER "${DEVKITARM}/bin/arm-none-eabi-gcc.exe")
set(CMAKE_CXX_COMPILER "${DEVKITARM}/bin/arm-none-eabi-g++.exe")
set(CMAKE_AR "${DEVKITARM}/bin/arm-none-eabi-ar.exe")
set(CMAKE_RANLIB "${DEVKITARM}/bin/arm-none-eabi-ranlib.exe")
set(CMAKE_OBJCOPY "${DEVKITARM}/bin/arm-none-eabi-objcopy.exe")

set(_CTR_ARCH "-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft")
set(_CTR_COMMON "-mword-relocations -ffunction-sections -D__3DS__ -DOK_3DS=1")
set(CMAKE_C_FLAGS_INIT "${_CTR_ARCH} ${_CTR_COMMON}")
set(CMAKE_CXX_FLAGS_INIT "${_CTR_ARCH} ${_CTR_COMMON}")
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "${_CTR_ARCH} -Wl,--gc-sections -L${DEVKITARM}/arm-none-eabi/lib/armv6k/fpu -L${DEVKITARM}/arm-none-eabi/lib -L${DEVKITPRO}/libctru/lib -L${DEVKITPRO}/portlibs/3ds/lib -specs=3dsx.specs")

set(CMAKE_FIND_ROOT_PATH "${DEVKITARM}" "${DEVKITPRO}/libctru" "${DEVKITPRO}/portlibs/3ds")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
