# Pinned packages. This is the only place that contains their versions, sources and hashes.
# Included by CMakeLists.txt, which reads the files, and by RestoreDependencies.cmake, which creates them.

set(MIDI2_VERSION "0.99.107-preview.15")
set(MIDI2_RELEASE_TAG "inbox-preview-15")
set(MIDI2_URL "https://github.com/microsoft/MIDI/releases/download/${MIDI2_RELEASE_TAG}/Windows.Devices.Midi2.${MIDI2_VERSION}.nupkg")
set(MIDI2_SHA256 "267a321f3d07ab4c6702684c674cf001f4198a91cc73d5d061dd03f160ff5c3f")

set(CPPWINRT_VERSION "3.1.261203.4")
set(CPPWINRT_URL "https://api.nuget.org/v3-flatcontainer/microsoft.windows.cppwinrt/${CPPWINRT_VERSION}/microsoft.windows.cppwinrt.${CPPWINRT_VERSION}.nupkg")
set(CPPWINRT_SHA256 "b4ed7506ff6feb92019a8a372e37f42b7313b2f7944aa298f18e788d67ac7db2")

# Source of the tag libmt32emu_2_8_6, named by its commit. Versions before 2.8.4 have a buffer overflow.
set(MUNT_VERSION "2.8.6")
set(MUNT_COMMIT "91d2205eb8f2591d177b257b92e2c75f830508de")
set(MUNT_URL "https://github.com/munt/munt/archive/${MUNT_COMMIT}.tar.gz")
set(MUNT_SHA256 "0aa5e04248f04386efa1b32b69fc47d07d058bb1ee39e581af3fb01f50574487")
set(MUNT_DLL_NAME "mt32emu-2.dll")

get_filename_component(default_deps_dir "${CMAKE_CURRENT_LIST_DIR}/../build/deps" ABSOLUTE)
set(DEPS_DIR "${default_deps_dir}" CACHE PATH "Folder of the restored packages")

# Versions are part of the folder names, so changing one never reuses old files.
set(MIDI2_PACKAGE_DIR "${DEPS_DIR}/Windows.Devices.Midi2.${MIDI2_VERSION}")
set(CPPWINRT_PACKAGE_DIR "${DEPS_DIR}/Microsoft.Windows.CppWinRT.${CPPWINRT_VERSION}")
set(WINRT_GENERATED_DIR "${DEPS_DIR}/generated-${MIDI2_VERSION}-${CPPWINRT_VERSION}")
set(MUNT_PACKAGE_DIR "${DEPS_DIR}/munt-${MUNT_VERSION}")
set(MUNT_SOURCE_DIR "${MUNT_PACKAGE_DIR}/munt-${MUNT_COMMIT}/mt32emu")

set(MIDI2_WINMD "${MIDI2_PACKAGE_DIR}/ref/native/Windows.Devices.Midi2.winmd")
set(MIDI2_RUNTIME_DLL "${MIDI2_PACKAGE_DIR}/runtimes/win-x64/native/Windows.Devices.Midi2.dll")
set(MIDI2_RUNTIME_PRI "${MIDI2_PACKAGE_DIR}/runtimes/win-x64/native/Windows.Devices.Midi2.pri")
