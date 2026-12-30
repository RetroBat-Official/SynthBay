cmake_minimum_required(VERSION 3.25)

include(cmake/ProductInfo.cmake)

project(${PRODUCT_NAME}
    VERSION ${PRODUCT_VERSION}
    LANGUAGES CXX RC
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static C++ runtime: no redistributable to install.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT WIN32)
    message(FATAL_ERROR "${PRODUCT_NAME} currently targets Windows.")
endif()

include(cmake/Dependencies.cmake)

foreach(required_file IN ITEMS
    "${MIDI2_WINMD}"
    "${MIDI2_RUNTIME_DLL}"
    "${MIDI2_RUNTIME_PRI}"
    "${MUNT_SOURCE_DIR}/CMakeLists.txt"
    "${FLUID_SOURCE_DIR}/CMakeLists.txt"
    "${GCEM_SOURCE_DIR}/include/gcem.hpp"
    "${WINRT_GENERATED_DIR}/winrt/base.h"
    "${WINRT_GENERATED_DIR}/winrt/Windows.Devices.Midi2.Transports.Loopback.h"
)
    if(NOT EXISTS "${required_file}")
        message(FATAL_ERROR
            "Dependency not found: ${required_file}\n"
            "Run this first: cmake -P cmake/RestoreDependencies.cmake"
        )
    endif()
endforeach()

set(GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(cmake/Product.h.in "${GENERATED_DIR}/Product.h" @ONLY)

# Gives a target the name of the product, and a version resource.
function(set_product_output target extension file_type description)
    set(RC_FILE_NAME "${PRODUCT_NAME}${extension}")
    set(RC_FILE_TYPE "${file_type}")
    set(RC_FILE_DESCRIPTION "${description}")
    set(RC_ICON "")
    if(ARGC GREATER 4)
        set(RC_ICON "1 ICON \"${CMAKE_CURRENT_SOURCE_DIR}/${ARGV4}\"")
        set_source_files_properties("${GENERATED_DIR}/${target}.rc" PROPERTIES
            OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${ARGV4}")
    endif()
    configure_file(cmake/Version.rc.in "${GENERATED_DIR}/${target}.rc" @ONLY)
    target_sources(${target} PRIVATE "${GENERATED_DIR}/${target}.rc")
    set_target_properties(${target} PROPERTIES OUTPUT_NAME "${PRODUCT_NAME}")
endfunction()

# Munt is under the LGPL: always a separate DLL that the user can replace, used through its C interface.
set(libmt32emu_SHARED ON)
set(libmt32emu_C_INTERFACE ON)
set(libmt32emu_CPP_INTERFACE OFF)
set(BUILD_TESTING OFF)
add_subdirectory("${MUNT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/munt" EXCLUDE_FROM_ALL)
set_target_properties(mt32emu PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
configure_file(cmake/Munt-NOTICE.txt.in "${GENERATED_DIR}/munt/NOTICE.txt" @ONLY)
configure_file(cmake/WindowsMidiServices-NOTICE.txt.in "${GENERATED_DIR}/windows-midi-services/NOTICE.txt" @ONLY)
configure_file(cmake/WindowsMidiServices-LICENSE.txt "${GENERATED_DIR}/windows-midi-services/LICENSE.txt" COPYONLY)

# FluidSynth is under the LGPL too. It only computes the sound: every driver, file format and
# optional library is off, so that its DLL needs nothing else. It is a separate CMake project,
# because it would add its own tests and options to ours. Always in Release, with its messages in
# build/<preset>/fluidsynth-log.
set(fluid_options "")
foreach(option IN ITEMS aufile dbus ipv6 jack ladspa libsndfile midishare network oss dsound wasapi waveout winmidi
    sdl3 pulseaudio pipewire readline openmp native-dls signalsmith)
    list(APPEND fluid_options "-Denable-${option}=OFF")
endforeach()
set(FLUID_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/fluidsynth")
set(FLUID_DLL "${FLUID_BUILD_DIR}/src/Release/${FLUID_DLL_NAME}")
set(FLUID_IMPORT_LIBRARY "${FLUID_BUILD_DIR}/src/Release/libfluidsynth-3.lib")
include(ExternalProject)
ExternalProject_Add(fluidsynth_build
    PREFIX "${CMAKE_CURRENT_BINARY_DIR}/fluidsynth-steps"
    SOURCE_DIR "${FLUID_SOURCE_DIR}"
    BINARY_DIR "${FLUID_BUILD_DIR}"
    CMAKE_ARGS ${fluid_options} "-DGCEM_INCLUDE_DIR=${GCEM_SOURCE_DIR}/include" -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
    BUILD_COMMAND "${CMAKE_COMMAND}" --build "${FLUID_BUILD_DIR}" --config Release --target libfluidsynth --parallel
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${FLUID_DLL}" "${FLUID_IMPORT_LIBRARY}"
    LOG_DIR "${CMAKE_CURRENT_BINARY_DIR}/fluidsynth-log"
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_OUTPUT_ON_FAILURE ON
)
file(MAKE_DIRECTORY "${FLUID_BUILD_DIR}/include") # filled by the build, but checked before
add_library(fluidsynth SHARED IMPORTED)
set_target_properties(fluidsynth PROPERTIES
    IMPORTED_LOCATION "${FLUID_DLL}"
    IMPORTED_IMPLIB "${FLUID_IMPORT_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${FLUID_SOURCE_DIR}/include;${FLUID_BUILD_DIR}/include"
)
add_dependencies(fluidsynth fluidsynth_build)
configure_file(cmake/FluidSynth-NOTICE.txt.in "${GENERATED_DIR}/fluidsynth/NOTICE.txt" @ONLY)

configure_file(cmake/Settings.ini.in "${GENERATED_DIR}/${PRODUCT_NAME}.example.ini" @ONLY)

# The code of the DLL, without its exports, so that the tests can use it too.
add_library(midi_core STATIC
    src/audio/AudioOutput.cpp
    src/audio/Player.cpp
    src/core/Checks.cpp
    src/core/Log.cpp
    src/core/ModuleFiles.cpp
    src/core/Settings.cpp
    src/core/TimedCall.cpp
    src/midi/LoopbackPorts.cpp
    src/midi/MessageParser.cpp
    src/midi/PortSession.cpp
    src/midi/WinmmPorts.cpp
    src/synth/DataSearch.cpp
    src/synth/FluidLibrary.cpp
    src/synth/Mt32Synth.cpp
    src/synth/MuntLibrary.cpp
    src/synth/SoundFontSynth.cpp
)

target_include_directories(midi_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${GENERATED_DIR}"
    PRIVATE
        "${WINRT_GENERATED_DIR}"
        "${MIDI2_PACKAGE_DIR}/build/native/include"
)

# SYNTH_EXPORTS is also set here: this code never imports the functions of the DLL.
target_compile_definitions(midi_core
    PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX
    PRIVATE SYNTH_EXPORTS MUNT_DLL_NAME="${MUNT_DLL_NAME}" FLUID_DLL_NAME="${FLUID_DLL_NAME}"
)
target_compile_options(midi_core PUBLIC /utf-8)
target_link_libraries(midi_core PUBLIC windowsapp winmm avrt mt32emu fluidsynth delayimp)
# Loaded on first use by src/synth/MuntLibrary.cpp and src/synth/FluidLibrary.cpp.
target_link_options(midi_core INTERFACE "/DELAYLOAD:${MUNT_DLL_NAME}" "/DELAYLOAD:${FLUID_DLL_NAME}")

add_library(midi_bridge SHARED src/api/Api.cpp)
target_include_directories(midi_bridge INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(midi_bridge PRIVATE SYNTH_EXPORTS)
target_link_libraries(midi_bridge PRIVATE midi_core)
set_product_output(midi_bridge ".dll" VFT_DLL "${PRODUCT_DLL_DESCRIPTION}")

add_executable(midi_cli src/cli/main.cpp)
target_include_directories(midi_cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${GENERATED_DIR}")
target_compile_definitions(midi_cli PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(midi_cli PRIVATE /utf-8)
target_link_libraries(midi_cli PRIVATE midi_bridge shell32 ole32)
set_product_output(midi_cli ".exe" VFT_APP "${PRODUCT_EXE_DESCRIPTION}" resources/app.ico)
# The DLL has the same base name, so the debug files would overwrite each other.
set_target_properties(midi_cli PROPERTIES PDB_NAME "${PRODUCT_NAME}.cli")

# The two files of Windows MIDI Services must be next to the program that loads the DLL.
add_custom_command(TARGET midi_bridge POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${MIDI2_RUNTIME_DLL}" "${MIDI2_RUNTIME_PRI}" "${FLUID_DLL}" "${GENERATED_DIR}/${PRODUCT_NAME}.example.ini"
        "$<TARGET_FILE_DIR:midi_bridge>"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
        "$<TARGET_FILE_DIR:midi_bridge>/licenses/munt" "$<TARGET_FILE_DIR:midi_bridge>/licenses/fluidsynth"
        "$<TARGET_FILE_DIR:midi_bridge>/licenses/gcem" "$<TARGET_FILE_DIR:midi_bridge>/licenses/windows-midi-services"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${GENERATED_DIR}/munt/NOTICE.txt" "${MUNT_SOURCE_DIR}/COPYING.LESSER.txt" "${MUNT_SOURCE_DIR}/AUTHORS.txt"
        "$<TARGET_FILE_DIR:midi_bridge>/licenses/munt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${GENERATED_DIR}/fluidsynth/NOTICE.txt" "${FLUID_SOURCE_DIR}/LICENSE" "${FLUID_SOURCE_DIR}/AUTHORS"
        "$<TARGET_FILE_DIR:midi_bridge>/licenses/fluidsynth"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${GCEM_SOURCE_DIR}/LICENSE" "${GCEM_SOURCE_DIR}/NOTICE.txt" "$<TARGET_FILE_DIR:midi_bridge>/licenses/gcem"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${GENERATED_DIR}/windows-midi-services/NOTICE.txt" "${GENERATED_DIR}/windows-midi-services/LICENSE.txt"
        "$<TARGET_FILE_DIR:midi_bridge>/licenses/windows-midi-services"
    COMMENT "Deploying the Windows MIDI Services runtime, the example settings and the licences"
    VERBATIM
)

# These tests create no MIDI port. midi_service needs a supported Windows.
enable_testing()
add_executable(midi_tests
    tests/UnitTests.cpp
    tests/SettingsTests.cpp
    tests/SoundFontTests.cpp
    tests/RomTests.cpp
    tests/PortTests.cpp
    tests/SoundTests.cpp
)
target_link_libraries(midi_tests PRIVATE midi_core midi_bridge)
add_test(NAME unit COMMAND midi_tests)
add_test(NAME midi_service COMMAND midi_tests --service)
