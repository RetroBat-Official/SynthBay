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

# Source of the tag v2.6.4, named by its commit. It corrects several memory errors with damaged SoundFonts.
set(FLUID_VERSION "2.6.4")
set(FLUID_COMMIT "38a823746e55b19aa703efaecd5933e214bc2d6f")
set(FLUID_URL "https://github.com/FluidSynth/fluidsynth/archive/${FLUID_COMMIT}.tar.gz")
set(FLUID_SHA256 "90d61c96c867c2e25b3530d389c4b3cf890cd744e2a8bed3924320816611f1a8")
set(FLUID_DLL_NAME "libfluidsynth-3.dll")

# Headers that FluidSynth needs to be built, at the commit that it asks for.
set(GCEM_COMMIT "012ae73c6d0a2cb09ffe86475f5c6fba3926e200")
set(GCEM_URL "https://github.com/kthohr/gcem/archive/${GCEM_COMMIT}.tar.gz")
set(GCEM_SHA256 "34ab0ee87a9eb26d3087fa9b49c2572ea8ee03db0c9705b83648301a3a3fc172")

get_filename_component(default_deps_dir "${CMAKE_CURRENT_LIST_DIR}/../build/deps" ABSOLUTE)
set(DEPS_DIR "${default_deps_dir}" CACHE PATH "Folder of the restored packages")

# Versions are part of the folder names, so changing one never reuses old files.
set(MIDI2_PACKAGE_DIR "${DEPS_DIR}/Windows.Devices.Midi2.${MIDI2_VERSION}")
set(CPPWINRT_PACKAGE_DIR "${DEPS_DIR}/Microsoft.Windows.CppWinRT.${CPPWINRT_VERSION}")
set(WINRT_GENERATED_DIR "${DEPS_DIR}/generated-${MIDI2_VERSION}-${CPPWINRT_VERSION}")
set(MUNT_PACKAGE_DIR "${DEPS_DIR}/munt-${MUNT_VERSION}")
set(MUNT_SOURCE_DIR "${MUNT_PACKAGE_DIR}/munt-${MUNT_COMMIT}/mt32emu")
set(FLUID_PACKAGE_DIR "${DEPS_DIR}/fluidsynth-${FLUID_VERSION}")
set(FLUID_SOURCE_DIR "${FLUID_PACKAGE_DIR}/fluidsynth-${FLUID_COMMIT}")
set(GCEM_PACKAGE_DIR "${DEPS_DIR}/gcem-${GCEM_COMMIT}")
set(GCEM_SOURCE_DIR "${GCEM_PACKAGE_DIR}/gcem-${GCEM_COMMIT}")

set(MIDI2_WINMD "${MIDI2_PACKAGE_DIR}/ref/native/Windows.Devices.Midi2.winmd")
set(MIDI2_RUNTIME_DLL "${MIDI2_PACKAGE_DIR}/runtimes/win-x64/native/Windows.Devices.Midi2.dll")
set(MIDI2_RUNTIME_PRI "${MIDI2_PACKAGE_DIR}/runtimes/win-x64/native/Windows.Devices.Midi2.pri")
