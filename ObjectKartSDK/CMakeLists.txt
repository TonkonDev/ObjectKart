cmake_minimum_required(VERSION 3.20)
project(CharacterSDK VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

set(SDK_ROOT    "${CMAKE_CURRENT_SOURCE_DIR}")
set(REPO_ROOT   "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(SDL2_ROOT   "${REPO_ROOT}/third_party/SDL2/x86_64-w64-mingw32")
set(STB_DIR     "${REPO_ROOT}/third_party")
set(IMGUI_DIR   "${SDK_ROOT}/third_party/imgui")
set(JSON_DIR    "${SDK_ROOT}/third_party")

if(NOT EXISTS "${SDL2_ROOT}/include/SDL2/SDL.h")
    message(FATAL_ERROR
        "SDL2 development files not found at ${SDL2_ROOT}.\n"
        "This project reuses the engine's vendored SDL2 package.")
endif()
if(NOT EXISTS "${IMGUI_DIR}/imgui.cpp")
    message(FATAL_ERROR
        "Dear ImGui not found at ${IMGUI_DIR}.\n"
        "Run Tools/fetch_dependencies.ps1 in ObjectKartSDK.")
endif()

# ---------------------------------------------------------------- core library
# Headless: no SDL, no OpenGL. Shared by the editor and the automated tests.
add_library(sdkcore STATIC
    src/core/Character.cpp
    src/core/Project.cpp
    src/core/Kart.cpp
    src/core/ImportPlan.cpp
    src/core/EnginePack.cpp
    src/core/EngineImport.cpp
    src/core/Pack.cpp
    src/assets/ImageIO.cpp
    src/assets/PngWrite.cpp
    src/platform/PathUtil.cpp
)
target_include_directories(sdkcore PUBLIC
    "${SDK_ROOT}/src"
    "${JSON_DIR}"
    "${STB_DIR}"
)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(sdkcore PRIVATE -Wall -Wextra)
endif()

# ------------------------------------------------------------- runtime library
add_library(sdkruntime STATIC runtime/CharacterSpriteSet.cpp)
target_include_directories(sdkruntime PUBLIC
    "${SDK_ROOT}/runtime"
    "${JSON_DIR}"
)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(sdkruntime PRIVATE -Wall -Wextra)
endif()

# ----------------------------------------------------------------- TODO ImGui
add_library(sdkimgui STATIC
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_sdl2.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp"
)
target_include_directories(sdkimgui PUBLIC
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
    "${SDL2_ROOT}/include/SDL2"
)
target_link_libraries(sdkimgui PUBLIC "${SDL2_ROOT}/lib/libSDL2.dll.a" opengl32)

# ----------------------------------------------------------------- main editor
add_executable(CharacterSDK
    src/main.cpp
    src/ui/App.cpp
    src/ui/AppDialogs.cpp
    src/ui/Theme.cpp
    src/gfx/Preview3D.cpp
    src/gfx/TextureCache.cpp
    src/gfx/GL.cpp
    src/platform/FileDialog.cpp
    src/debug/RenderProbe.cpp
)
target_include_directories(CharacterSDK PRIVATE
    "${SDK_ROOT}/src"
    "${SDL2_ROOT}/include/SDL2"
)
target_link_libraries(CharacterSDK PRIVATE
    sdkcore
    sdkimgui
    "${SDL2_ROOT}/lib/libSDL2.dll.a"
    opengl32
    comdlg32
    ole32
    shell32
    uuid
    mingw32
)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(CharacterSDK PRIVATE -Wall -Wextra)
endif()
target_link_options(CharacterSDK PRIVATE -static-libgcc -static-libstdc++ -mwindows)

add_custom_command(TARGET CharacterSDK POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${SDL2_ROOT}/bin/SDL2.dll" "$<TARGET_FILE_DIR:CharacterSDK>"
    COMMENT "Staging SDL2.dll next to the editor"
)

# ---------------------------------------------------------------------- tests
add_executable(CharacterSDKTests tests/SelfTest.cpp)
target_link_libraries(CharacterSDKTests PRIVATE sdkcore sdkruntime)
target_include_directories(CharacterSDKTests PRIVATE "${SDK_ROOT}/src")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(CharacterSDKTests PRIVATE -Wall -Wextra)
endif()
target_link_options(CharacterSDKTests PRIVATE -static-libgcc -static-libstdc++)

enable_testing()
add_test(NAME sdk-self-tests COMMAND CharacterSDKTests)
set_tests_properties(sdk-self-tests PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
