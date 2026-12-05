set(CTR_SDL2 "${DEVKITPRO}/portlibs/3ds")
set(CTR_LIBS "${DEVKITPRO}/libctru/lib")

find_program(CTR_3DSXTOOL NAMES 3dsxtool 3dsxtool.exe HINTS "${DEVKITPRO}/tools/bin" REQUIRED)
find_program(CTR_SMDHTOOL NAMES smdhtool smdhtool.exe HINTS "${DEVKITPRO}/tools/bin" REQUIRED)
set(CTR_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/main_3ds.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Citro3DRenderer.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../PC/SDLPlatform.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../PC/OggDecoder.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Game/GameApp.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Game/KartVisual.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Game/TrackMesh.cpp"
)

add_executable(ObjectKart3DS ${CTR_SOURCES})
target_include_directories(ObjectKart3DS PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../PC"
    "${CMAKE_CURRENT_SOURCE_DIR}/../.."
    "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party"
    "${DEVKITPRO}/libctru/include"
    "${CTR_SDL2}/include"
    "${CTR_SDL2}/include/SDL2"
)
target_link_directories(ObjectKart3DS PRIVATE
    "${CTR_LIBS}"
    "${CTR_SDL2}/lib"
)
target_link_libraries(ObjectKart3DS PRIVATE
    ObjectKartEngine
    SDL2main
    SDL2
    citro3d
    ctru
    m
)
# 3dsx.specs is already supplied by the toolchain; repeating it makes GCC
# fail with a duplicate spec rename.
target_link_options(ObjectKart3DS PRIVATE -Wl,--gc-sections)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ObjectKart3DS PRIVATE -Wall -Wextra)
endif()

# Package the runtime content into a ROMFS so the game runs from the Homebrew
# Launcher without copying Content/ to the SD card first.
add_custom_command(TARGET ObjectKart3DS POST_BUILD
    COMMAND "${CTR_SMDHTOOL}" --create
        "ObjectKart"
        "ObjectKart Nintendo 3DS"
        "ObjectKart"
        "${DEVKITPRO}/libctru/default_icon.png"
        "${CMAKE_CURRENT_BINARY_DIR}/ObjectKart3DS.smdh"
    COMMAND "${CTR_3DSXTOOL}"
        "$<TARGET_FILE:ObjectKart3DS>"
        "${CMAKE_CURRENT_BINARY_DIR}/ObjectKart3DS.3dsx"
        "--smdh=${CMAKE_CURRENT_BINARY_DIR}/ObjectKart3DS.smdh"
        "--romfs=${CMAKE_CURRENT_SOURCE_DIR}/../../Content"
    COMMENT "Packaging ObjectKart3DS.3dsx with SMDH and embedded Content"
)
