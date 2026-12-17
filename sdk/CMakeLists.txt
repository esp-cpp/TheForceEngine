# Dark Forces (The Force Engine) as an emulator-SDK core: one file,
# darkforces.core, which runs on any firmware with the SDK (esp-cpp/emu-sdk,
# 1.5: touch). The port's own glue (../port, written for the firmwares'
# BoxEmu) builds on emu-sdk's compat layer (COMPAT), with its SDK paths
# (EMU_SDK_CORE_BUILD), and espp's own Task for its audio task (ESPP).
#
#   cmake -S sdk -B build-sdk -G Ninja -DEMU_SDK_DIR=<emu-sdk> -DEMU_SDK_ESPP_DIR=<espp> \
#         -DCMAKE_TOOLCHAIN_FILE=<emu-sdk>/cmake/toolchain-<chip>.cmake
#   cmake --build build-sdk        # -> build-sdk/darkforces.core
cmake_minimum_required(VERSION 3.20)
project(darkforces-core C CXX ASM)

if(NOT EMU_SDK_DIR)
  message(FATAL_ERROR "-DEMU_SDK_DIR=<the emu-sdk checkout>")
endif()
include("${EMU_SDK_DIR}/cmake/emu_core.cmake")

set(P "${CMAKE_CURRENT_LIST_DIR}/..")
set(T "${P}/tfe")
# (the firmwares' list)
set(TFE_SRC_DIRS
  "${T}/TFE_System"
  "${T}/TFE_Memory"
  "${T}/TFE_FileSystem"
  "${T}/TFE_Archive"
  "${T}/TFE_Asset"
  "${T}/TFE_Audio"
  "${T}/TFE_Audio/MidiSynth"
  "${T}/TFE_Input"
  "${T}/TFE_Settings"
  "${T}/TFE_Game"
  "${T}/TFE_Outlaws"
  "${T}/TFE_Jedi/Collision"
  "${T}/TFE_Jedi/IMuse"
  "${T}/TFE_Jedi/InfSystem"
  "${T}/TFE_Jedi/Level"
  "${T}/TFE_Jedi/Math"
  "${T}/TFE_Jedi/Memory"
  "${T}/TFE_Jedi/Serialization"
  "${T}/TFE_Jedi/Task"
  "${T}/TFE_Jedi/Renderer"
  "${T}/TFE_Jedi/Renderer/RClassic_Fixed"
  "${T}/TFE_Jedi/Renderer/RClassic_Fixed/robj3d_fixed"
  "${T}/TFE_DarkForces"
  "${T}/TFE_DarkForces/Actor"
  "${T}/TFE_DarkForces/GameUI"
  "${T}/TFE_DarkForces/Landru"
  )
set(sources)
foreach(dir "${P}/port" "${P}/port/platform" ${TFE_SRC_DIRS})
  file(GLOB found "${dir}/*.c" "${dir}/*.cpp")
  list(APPEND sources ${found})
endforeach()
# The renderer and the OPL3 synthesizer are the hot paths: optimized for speed,
# the rest for size (as the firmwares build it)
file(GLOB_RECURSE hot
  "${T}/TFE_Jedi/Renderer/*.cpp" "${T}/TFE_Jedi/Math/*.cpp" "${T}/TFE_Audio/MidiSynth/*.c"
  "${T}/TFE_Audio/MidiSynth/*.cpp" "${T}/TFE_Jedi/IMuse/imDigitalSound.cpp")
set_source_files_properties(${hot} PROPERTIES COMPILE_OPTIONS "-O2")
execute_process(COMMAND git describe --always --dirty --tags WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
                OUTPUT_VARIABLE version OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)

emu_sdk_add_core(darkforces
  VERSION "${version}"
  COMPAT
  ESPP task
  SOURCES ${sources} "${CMAKE_CURRENT_LIST_DIR}/darkforces_core.cpp"
  INCLUDE_DIRS "${P}/port/include" "${T}" "${P}/port/platform"
  DEFINITIONS TFE_ESPBOX=1 "TFE_ESPBOX_BASE_DIR=\"/sdcard/darkforces/\"" "DARKFORCES_CORE_VERSION=\"${version}\""
  OPTIONS -Os -Wno-error -Wno-type-limits -Wno-ignored-qualifiers -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-function -Wno-switch -Wno-sign-compare -Wno-missing-field-initializers -Wno-format -Wno-format-truncation -Wno-error=maybe-uninitialized -Wno-error=array-bounds -Wno-error=stringop-overflow -Wno-error=stringop-truncation -Wno-error=deprecated-declarations -Wno-error=narrowing -Wno-error=address -Wno-error=class-memaccess -Wno-error=reorder -Wno-error=parentheses -Wno-error=misleading-indentation -Wno-error=int-in-bool-context -Wno-error=sequence-point -Wno-error=strict-aliasing -Wno-error=char-subscripts -Wno-error=unused-value -Wno-error=implicit-fallthrough $<$<COMPILE_LANGUAGE:C>:-Wno-error=incompatible-pointer-types> $<$<COMPILE_LANGUAGE:C>:-Wno-error=discarded-qualifiers> )
