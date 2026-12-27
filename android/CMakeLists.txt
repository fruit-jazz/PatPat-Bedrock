cmake_minimum_required(VERSION 3.22)
project(patpat_android VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT ANDROID OR NOT CMAKE_ANDROID_ARCH_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "Build with scripts/build.ps1: the mod is for Android arm64-v8a only.")
endif()

# The loader inside LeviLauncher 1.7.8. Its structures change between versions, so the commit is pinned.
include(FetchContent)
FetchContent_Declare(
    preloader_android
    GIT_REPOSITORY https://github.com/LiteLDev/preloader-android.git
    GIT_TAG cc08b40a31471d3e2dedb267f5f17b28da2b0604
)
# stb_vorbis.c, which reads the sounds
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7
)
FetchContent_MakeAvailable(preloader_android stb)

add_library(patpat SHARED
    src/main.cpp
    src/game/Draw.cpp
    src/game/Game.cpp
    src/game/Packets.cpp
    src/game/Signatures.cpp
    src/patpat/Animations.cpp
    src/patpat/Crash.cpp
    src/patpat/Hooks.cpp
    src/patpat/MobNames.cpp
    src/patpat/Network.cpp
    src/patpat/Pats.cpp
    src/patpat/Settings.cpp
    src/patpat/Sound.cpp
    src/patpat/Stats.cpp
    src/patpat/Status.cpp
    "${stb_SOURCE_DIR}/stb_vorbis.c"
)
target_include_directories(patpat PRIVATE src)
target_compile_definitions(patpat PRIVATE PATPAT_VERSION="${PROJECT_VERSION}" PATPAT_ASSETS="${CMAKE_SOURCE_DIR}/assets" PATPAT_SOURCES="${CMAKE_SOURCE_DIR}/src")
# Not ours, and only reads from memory.
set_source_files_properties("${stb_SOURCE_DIR}/stb_vorbis.c" PROPERTIES
    COMPILE_DEFINITIONS "STB_VORBIS_NO_STDIO;STB_VORBIS_NO_PUSHDATA_API"
    COMPILE_OPTIONS "-w")
# .incbin is not seen by the compiler's dependency files.
file(GLOB PATPAT_SOUNDS CONFIGURE_DEPENDS assets/sounds/*.ogg assets/collection/*/*.ogg)
set_source_files_properties(src/patpat/Sound.cpp PROPERTIES OBJECT_DEPENDS "${PATPAT_SOUNDS}")
set_source_files_properties(src/patpat/Animations.cpp PROPERTIES OBJECT_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/patpat/generated/rectangles.bin")
target_compile_options(patpat PRIVATE -Wall -Wextra -fvisibility=hidden -fvisibility-inlines-hidden)
target_link_options(patpat PRIVATE -Wl,-z,max-page-size=16384 -Wl,--no-undefined -Wl,--gc-sections)
target_link_libraries(patpat PRIVATE preloader log aaudio)

set(PACKAGE_DIR "${CMAKE_BINARY_DIR}/package/PatPat")
set(PACKAGE_FILE "${CMAKE_SOURCE_DIR}/dist/PatPat-Android-${PROJECT_VERSION}.levipack")
configure_file(manifest.json.in "${CMAKE_BINARY_DIR}/manifest.json" @ONLY)
add_custom_target(package ALL
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${PACKAGE_DIR}" "${CMAKE_SOURCE_DIR}/dist"
    COMMAND "${CMAKE_STRIP}" --strip-unneeded -o "${PACKAGE_DIR}/libpatpat.so" "$<TARGET_FILE:patpat>"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_BINARY_DIR}/manifest.json" "${PACKAGE_DIR}/manifest.json"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/assets/icon.png" "${PACKAGE_DIR}/icon.png"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/assets/collection/NOTICE.txt" "${PACKAGE_DIR}/NOTICE.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/LICENSE" "${CMAKE_SOURCE_DIR}/LICENSE.BedrockTools" "${PACKAGE_DIR}"
    COMMAND "${CMAKE_COMMAND}" -E chdir "${CMAKE_BINARY_DIR}/package" "${CMAKE_COMMAND}" -E tar cf "${PACKAGE_FILE}" --format=zip PatPat
    DEPENDS patpat
    VERBATIM
)
