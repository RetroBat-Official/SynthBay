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
configure_file(cmake/Munt-NOTICE.txt.in "${GENERATED_DIR}/NOTICE.txt" @ONLY)

# The code of the DLL, without its exports, so that the tests can use it too.
add_library(midi_core STATIC
    src/audio/AudioOutput.cpp
    src/audio/Player.cpp
    src/core/Checks.cpp
    src/core/Log.cpp
    src/core/ModuleFiles.cpp
    src/core/TimedCall.cpp
    src/midi/LoopbackPorts.cpp
    src/midi/MessageParser.cpp
    src/midi/PortSession.cpp
    src/midi/WinmmPorts.cpp
    src/synth/Mt32Synth.cpp
    src/synth/MuntLibrary.cpp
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
    PRIVATE SYNTH_EXPORTS MUNT_DLL_NAME="${MUNT_DLL_NAME}"
)
target_compile_options(midi_core PUBLIC /utf-8)
target_link_libraries(midi_core PUBLIC windowsapp winmm avrt mt32emu delayimp)
# Loaded on first use by src/synth/MuntLibrary.cpp.
target_link_options(midi_core INTERFACE "/DELAYLOAD:${MUNT_DLL_NAME}")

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
set_product_output(midi_cli ".exe" VFT_APP "${PRODUCT_EXE_DESCRIPTION}")
# The DLL has the same base name, so the debug files would overwrite each other.
set_target_properties(midi_cli PROPERTIES PDB_NAME "${PRODUCT_NAME}.cli")

# Both files must be next to the program that loads the DLL.
add_custom_command(TARGET midi_bridge POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${MIDI2_RUNTIME_DLL}" "${MIDI2_RUNTIME_PRI}" "$<TARGET_FILE_DIR:midi_bridge>"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:midi_bridge>/licenses/munt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${GENERATED_DIR}/NOTICE.txt" "${MUNT_SOURCE_DIR}/COPYING.LESSER.txt" "${MUNT_SOURCE_DIR}/AUTHORS.txt"
        "$<TARGET_FILE_DIR:midi_bridge>/licenses/munt"
    COMMENT "Deploying the Windows MIDI Services runtime and the licence of Munt"
    VERBATIM
)

# These tests create no MIDI port. midi_service needs a supported Windows.
enable_testing()
add_executable(midi_tests tests/UnitTests.cpp tests/RomTests.cpp tests/PortTests.cpp tests/SoundTests.cpp)
target_link_libraries(midi_tests PRIVATE midi_core midi_bridge)
add_test(NAME unit COMMAND midi_tests)
add_test(NAME midi_service COMMAND midi_tests --service)
