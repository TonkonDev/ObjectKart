set(VITA_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/main_vita.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../Nintendo3DS/SDLSoftwareRenderer.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../PC/SDLPlatform.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../PC/OggDecoder.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Game/GameApp.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Game/KartVisual.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Game/TrackMesh.cpp"
)

add_executable(ObjectKartVita ${VITA_SOURCES})
target_compile_definitions(ObjectKartVita PRIVATE OK_VITA=1 __VITA__=1)
target_include_directories(ObjectKartVita PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../Nintendo3DS"
    "${CMAKE_CURRENT_SOURCE_DIR}/../PC"
    "${CMAKE_CURRENT_SOURCE_DIR}/../.."
    "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party"
)
find_package(SDL2 REQUIRED)
target_link_libraries(ObjectKartVita PRIVATE
    ObjectKartEngine
    SDL2::SDL2main
    SDL2::SDL2-static
    m
)
target_link_options(ObjectKartVita PRIVATE -Wl,--gc-sections)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ObjectKartVita PRIVATE -Wall -Wextra)
endif()

# Stage Content next to the executable for VPK packaging.
add_custom_command(TARGET ObjectKartVita POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/../../Content" "${CMAKE_CURRENT_BINARY_DIR}/Content"
    COMMENT "Staging Content next to the Vita executable"
)

include("${VITASDK}/share/vita.cmake")
vita_create_self(ObjectKartVitaSelf ObjectKartVita)
vita_create_vpk(ObjectKartVitaVpk OBAK00001 ObjectKartVitaSelf
    VERSION 01.00
    NAME "ObjectKart"
    FILE "${CMAKE_CURRENT_BINARY_DIR}/Content" "Content"
)

add_custom_command(TARGET ObjectKartVitaVpk-vpk POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_BINARY_DIR}/ObjectKartVitaVpk"
        "${CMAKE_CURRENT_BINARY_DIR}/ObjectKartVita.vpk"
    COMMENT "Renaming Vita VPK output to .vpk"
)