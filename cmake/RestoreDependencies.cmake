# Downloads the pinned packages, checks their hashes and generates the C++/WinRT headers.
#
#   cmake -P cmake/RestoreDependencies.cmake
#
# To use another folder, pass -DDEPS_DIR=<absolute path> before -P, and again when configuring.
# Finished steps are skipped. Delete the folder to start again.

cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/Dependencies.cmake")

# Work in a temporary folder and rename at the end: a folder with its final name is always complete.
function(restore_package url sha256 destination)
    if(EXISTS "${destination}")
        message(STATUS "Already present: ${destination}")
        return()
    endif()

    set(archive "${destination}.archive")
    set(partial "${destination}.partial")
    message(STATUS "Downloading ${url}")
    # Does nothing if the file is already there with the right hash.
    file(DOWNLOAD "${url}" "${archive}"
        EXPECTED_HASH "SHA256=${sha256}"
        TLS_VERIFY ON
        INACTIVITY_TIMEOUT 60
    )

    file(REMOVE_RECURSE "${partial}")
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${partial}")
    file(RENAME "${partial}" "${destination}")
    file(REMOVE "${archive}")
endfunction()

restore_package("${MIDI2_URL}" "${MIDI2_SHA256}" "${MIDI2_PACKAGE_DIR}")
restore_package("${CPPWINRT_URL}" "${CPPWINRT_SHA256}" "${CPPWINRT_PACKAGE_DIR}")
restore_package("${MUNT_URL}" "${MUNT_SHA256}" "${MUNT_PACKAGE_DIR}")
restore_package("${FLUID_URL}" "${FLUID_SHA256}" "${FLUID_PACKAGE_DIR}")
restore_package("${GCEM_URL}" "${GCEM_SHA256}" "${GCEM_PACKAGE_DIR}")

if(EXISTS "${WINRT_GENERATED_DIR}")
    message(STATUS "Already present: ${WINRT_GENERATED_DIR}")
else()
    message(STATUS "Generating the C++/WinRT headers from the installed Windows SDK")
    set(partial "${WINRT_GENERATED_DIR}.partial")
    file(REMOVE_RECURSE "${partial}")
    file(MAKE_DIRECTORY "${partial}")
    execute_process(
        COMMAND "${CPPWINRT_PACKAGE_DIR}/bin/cppwinrt.exe"
            -input sdk -input "${MIDI2_WINMD}" -reference sdk -output "${partial}" -base
        RESULT_VARIABLE result
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "cppwinrt.exe failed (${result}). Is a Windows 11 SDK installed?")
    endif()
    file(RENAME "${partial}" "${WINRT_GENERATED_DIR}")
endif()

message(STATUS "Dependencies ready in ${DEPS_DIR}")
