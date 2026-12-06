cmake_minimum_required(VERSION 3.20)
project(ObjectKart VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

file(GLOB_RECURSE ENGINE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Engine/*.cpp")
add_library(ObjectKartEngine STATIC ${ENGINE_SOURCES})
target_include_directories(ObjectKartEngine PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/Engine"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ObjectKartEngine PRIVATE -Wall -Wextra)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Nintendo3DS")
    add_subdirectory(Platforms/Nintendo3DS)
    return()
endif()

if(VITA)
    add_subdirectory(Platforms/PSVita)
    return()
endif()

enable_testing()

set(SDL2_MINGW_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/SDL2/x86_64-w64-mingw32")
if(NOT EXISTS "${SDL2_MINGW_ROOT}/include/SDL2/SDL.h")
    message(FATAL_ERROR "SDL2 development files missing at ${SDL2_MINGW_ROOT}")
endif()

file(GLOB PC_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/PC/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Game/*.cpp"
)

add_executable(ObjectKart
    ${PC_SOURCES}
    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/TestSuites.cpp"
)
target_include_directories(ObjectKart PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platforms/PC"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tests"
    "${SDL2_MINGW_ROOT}/include/SDL2"
)
target_link_libraries(ObjectKart PRIVATE
    ObjectKartEngine
    "${SDL2_MINGW_ROOT}/lib/libSDL2.dll.a"
    opengl32
    mingw32
)
target_link_options(ObjectKart PRIVATE -static-libgcc -static-libstdc++)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ObjectKart PRIVATE -Wall -Wextra)
endif()

add_custom_command(TARGET ObjectKart POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${SDL2_MINGW_ROOT}/bin/SDL2.dll" "$<TARGET_FILE_DIR:ObjectKart>"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/Content" "$<TARGET_FILE_DIR:ObjectKart>/Content"
    COMMENT "Staging SDL2 runtime and content next to the executable"
)

add_executable(ObjectKartTests
    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/TestMain.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/TestSuites.cpp"
)
target_include_directories(ObjectKartTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Tests")
target_link_libraries(ObjectKartTests PRIVATE ObjectKartEngine)
target_link_options(ObjectKartTests PRIVATE -static-libgcc -static-libstdc++)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ObjectKartTests PRIVATE -Wall -Wextra)
endif()

add_executable(ObjectKartContentValidator "${CMAKE_CURRENT_SOURCE_DIR}/Tools/ContentValidator/main.cpp")
target_link_libraries(ObjectKartContentValidator PRIVATE ObjectKartEngine)
target_link_options(ObjectKartContentValidator PRIVATE -static-libgcc -static-libstdc++)

add_test(NAME engine-tests COMMAND ObjectKartTests "${CMAKE_CURRENT_SOURCE_DIR}/Content")
add_test(NAME content-validation COMMAND ObjectKart --validate-content --content "${CMAKE_CURRENT_SOURCE_DIR}/Content")
add_test(NAME headless-race COMMAND ObjectKart --headless-race --content "${CMAKE_CURRENT_SOURCE_DIR}/Content")
set_tests_properties(engine-tests content-validation headless-race PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
