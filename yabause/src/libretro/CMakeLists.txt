# Cœur libretro de Mimas (mimas_libretro.so), construit par CMake.
#
# Seul build du cœur : le Makefile de ce dossier ne fait qu'appeler CMake.
cmake_minimum_required(VERSION 3.20)
project(mimas_libretro C CXX)

set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(RETRO ${CMAKE_CURRENT_SOURCE_DIR}/libretro-common)
set(CHDR ${SRC}/tools/libchdr)
set(LZMA ${CHDR}/deps/lzma-16.04)
set(FLAC ${CHDR}/deps/flac-1.3.2)
set(ZLIB ${CHDR}/deps/zlib-1.2.11)
set(MOIRA ${SRC}/core/m68k/moira)

# 68000 du son : Moira (Dirk W. Hoffmann, licence MIT, core/m68k/MOIRA.txt), en mode précis :
# exact au cycle de bus (tests/m68k). Bibliothèque à part : ses propres réglages (les mêmes que
# tests/m68k/construire_moira.sh) et pas de -ffast-math.
add_library(moira STATIC
  ${MOIRA}/Moira.cpp ${MOIRA}/MoiraCore68000.cpp ${MOIRA}/MoiraCore68010.cpp ${MOIRA}/MoiraCore68020.cpp
  ${MOIRA}/MoiraDebugger.cpp ${MOIRA}/Cache/Cache.cpp
  ${MOIRA}/FPU/MFloat80.cpp ${MOIRA}/FPU/FpuEnv.cpp ${MOIRA}/FPU/FpuEnvMath.cpp ${MOIRA}/FPU/FpuFormats.cpp ${MOIRA}/FPU/FPU.cpp
  ${MOIRA}/MMU/MMU030.cpp ${MOIRA}/MMU/MMU040.cpp
  ${SRC}/core/m68k/m68kbus.cpp)
set_target_properties(moira PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_definitions(moira PRIVATE MOIRA_PRECISE_TIMING=true MOIRA_EMULATE_ADDRESS_ERROR=true
  MOIRA_VIRTUAL_API=false MOIRA_ENABLE_DASM=false)
target_include_directories(moira PRIVATE ${MOIRA} ${SRC}/core/m68k)
if(WIN32)
  # MinGW : pas de LTO (objets LTO dans une archive statique mal lus par l'éditeur de liens)
  target_compile_options(moira PRIVATE -O3 -w)
else()
  target_compile_options(moira PRIVATE -O3 -w -flto=auto)
  target_link_options(moira INTERFACE -flto=auto)
endif()

set(SOURCES
  ${SRC}/sys/bios/src/bios.c
  ${SRC}/core/cd/libretro/cd-libretro.c
  ${SRC}/utils/src/cheat.c
  ${SRC}/utils/src/db.c
  ${SRC}/sys/memory/src/cs0.c
  ${SRC}/sys/memory/src/cs1.c
  ${SRC}/sys/memory/src/cs2.c
  ${SRC}/sys/memory/src/mpeg_carte.c
  ${SRC}/sys/memory/src/mpeg_dec.c
  ${SRC}/sys/memory/src/decrypt.c
  ${SRC}/sys/memory/src/eeprom.c
  ${SRC}/utils/src/error.c
  ${SRC}/tools/junzip/junzip.c
  ${SRC}/sys/memory/src/memory.c
  ${SRC}/sys/state/src/savestate.c
  ${SRC}/sys/state/src/savestate_io.c
  ${SRC}/sys/state/src/savestate_info.c
  ${SRC}/core/peripheral/common/peripheral.c
  ${SRC}/sys/scsp/src/scspdsp.c
  ${SRC}/sys/scsp/src/scsp.c
  ${SRC}/sys/scsp/src/scspbus.c
  ${SRC}/sys/scu/src/scu.c
  ${SRC}/sys/scu/src/scudsp.c
  ${SRC}/sys/sh2/src/sh2core.c
  ${SRC}/sys/smpc/src/smpc.c
  ${SRC}/ctrl/src/stv.c
  ${SRC}/core/m68k/m68kcore.c
  ${SRC}/core/sh2/sh2_mimas/src/sh2int.c
  ${SRC}/core/sh2/sh2_mimas/src/sh2dyn.c
  ${SRC}/core/sh2/sh2_mimas/src/sh2_opcodes.c
  ${SRC}/core/sound/dummy/snddummy.c
  ${SRC}/sys/vdp1/src/vdp1.c
  ${SRC}/sys/vdp1/src/vdp1_exact.c
  ${SRC}/sys/vdp2/src/vdp2.c
  ${SRC}/ctrl/src/yabause.c
  ${SRC}/core/m68k/m68kmoira.c
  ${SRC}/ctrl/threads/thr-linux.c
  ${RETRO}/compat/compat_posix_string.c
  ${RETRO}/compat/compat_strl.c
  ${RETRO}/compat/fopen_utf8.c
  ${RETRO}/encodings/encoding_utf.c
  ${RETRO}/file/file_path.c
  ${RETRO}/file/file_path_io.c
  ${RETRO}/compat/compat_strcasestr.c
  ${RETRO}/vfs/vfs_implementation.c
  ${RETRO}/streams/file_stream.c
  ${RETRO}/time/rtime.c
  ${RETRO}/string/stdstring.c
  ${RETRO}/rthreads/rthreads.c
  ${CMAKE_CURRENT_SOURCE_DIR}/libretro.c
  ${CMAKE_CURRENT_SOURCE_DIR}/vfs_fopen.c
  ${CMAKE_CURRENT_SOURCE_DIR}/journal_plantage.c
  ${CHDR}/src/chd.c
  ${CHDR}/src/bitstream.c
  ${CHDR}/src/huffman.c
  ${CHDR}/src/flac.c
  ${CHDR}/src/cdrom.c
  ${FLAC}/src/libFLAC/stream_decoder.c
  ${FLAC}/src/libFLAC/format.c
  ${FLAC}/src/libFLAC/bitreader.c
  ${FLAC}/src/libFLAC/crc.c
  ${FLAC}/src/libFLAC/memory.c
  ${FLAC}/src/libFLAC/lpc.c
  ${FLAC}/src/libFLAC/cpu.c
  ${FLAC}/src/libFLAC/md5.c
  ${FLAC}/src/libFLAC/fixed.c
  ${LZMA}/C/LzmaEnc.c
  ${LZMA}/C/LzFind.c
  ${LZMA}/C/LzmaDec.c
  ${ZLIB}/adler32.c
  ${ZLIB}/compress.c
  ${ZLIB}/deflate.c
  ${ZLIB}/trees.c
  ${ZLIB}/uncompr.c
  ${ZLIB}/crc32.c
  ${ZLIB}/inffast.c
  ${ZLIB}/inflate.c
  ${ZLIB}/inftrees.c
  ${ZLIB}/zutil.c
)

# Rendu Vulkan : volk (chargement des fonctions) et glslang (GLSL vers SPIR-V à l'exécution).
include(FetchContent)
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(ENABLE_SPVREMAPPER OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(VOLK_PULL_IN_VULKAN ON CACHE BOOL "" FORCE)
FetchContent_Declare(volk GIT_REPOSITORY https://github.com/zeux/volk.git GIT_TAG vulkan-sdk-1.4.304.0 GIT_SHALLOW TRUE)
FetchContent_Declare(glslang GIT_REPOSITORY https://github.com/KhronosGroup/glslang.git GIT_TAG vulkan-sdk-1.4.304.0 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(volk glslang)
# Windows (MinGW, outils/windows/construire.sh) : pas d'en-têtes Vulkan du système, on prend ceux
# de la même version du SDK.
if(WIN32)
  FetchContent_Declare(vulkan_headers GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
    GIT_TAG vulkan-sdk-1.4.304.0 GIT_SHALLOW TRUE)
  FetchContent_Populate(vulkan_headers)
  target_include_directories(volk PUBLIC ${vulkan_headers_SOURCE_DIR}/include)
endif()
foreach(t glslang glslang-default-resource-limits SPIRV MachineIndependent GenericCodeGen OSDependent volk)
  if(TARGET ${t})
    set_target_properties(${t} PROPERTIES POSITION_INDEPENDENT_CODE ON)
  endif()
endforeach()

list(APPEND SOURCES
  ${SRC}/core/video/vulkan/vk_core.c
  ${SRC}/core/video/vulkan/vk_backend.c
  ${SRC}/core/video/vulkan/vk_vdp1.c
  ${SRC}/core/video/vulkan/vk_nbg.c
  ${SRC}/core/video/vulkan/vk_vdp2_snap.c
  ${SRC}/core/video/vulkan/vk_oracle.c
  ${SRC}/core/video/vulkan/vk_oracle_vdp1.c
  ${SRC}/core/video/oracle/vdp2_oracle.c
  ${SRC}/core/video/vulkan/vk_vdp1_fil.c
  ${SRC}/core/video/vulkan/vidcs.c
  ${SRC}/core/video/vulkan/vdp1_compute.c
  ${SRC}/core/video/vulkan/vidshared.c
  ${SRC}/core/video/vulkan/ygl_state.c
  ${SRC}/core/video/vulkan/vdp2_compose_glsl.c
  ${SRC}/core/video/vulkan/output_glsl.c)

# Identité du build pour les sauvegardes d'état : commit, arbre sale, empreinte des
# modifications. La cible tourne à CHAQUE compilation (pas seulement à la configuration) ;
# le script ne réécrit l'en-tête que s'il change.
set(MIMAS_GIT_INFO_DIR ${CMAKE_CURRENT_BINARY_DIR}/git-info)
add_custom_target(mimas_git_info ALL
  COMMAND sh ${SRC}/../../outils/git-info.sh ${MIMAS_GIT_INFO_DIR}/mimas_git_info.h
  BYPRODUCTS ${MIMAS_GIT_INFO_DIR}/mimas_git_info.h
  COMMENT "Identité git du build" VERBATIM)

add_library(mimas_libretro MODULE ${SOURCES})
add_dependencies(mimas_libretro mimas_git_info)
target_link_libraries(mimas_libretro PRIVATE moira volk glslang glslang-default-resource-limits)
set_target_properties(mimas_libretro PROPERTIES PREFIX "" OUTPUT_NAME mimas_libretro)
target_include_directories(mimas_libretro PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR} ${SRC}
  ${SRC}/sys/bios/include ${SRC}/sys/vdp1/include ${SRC}/sys/vdp2/include ${SRC}/sys/sh2/include
  ${SRC}/sys/memory/include ${SRC}/sys/state/include ${MIMAS_GIT_INFO_DIR} ${SRC}/sys/smpc/include ${SRC}/sys/scsp/include ${SRC}/sys/scu/include
  ${SRC}/core/sh2/sh2_mimas/include ${SRC}/core/video ${SRC}/core/video/vulkan
  ${SRC}/core/peripheral/common ${SRC}/core/m68k
  ${SRC}/utils/include ${SRC}/tools/junzip ${SRC}/ctrl/include ${SRC}/ctrl/threads
  ${RETRO}/include ${CHDR}/src ${LZMA}/C ${CHDR}/deps/crypto ${FLAC}/include ${FLAC}/src/libFLAC/include ${ZLIB})

execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                OUTPUT_VARIABLE MIMAS_GIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
target_compile_definitions(mimas_libretro PRIVATE
  __LIBRETRO__ VERSION="2.7.0" HAVE_LROUND _7ZIP_ST FLAC__HAS_OGG=0 FLAC__NO_DLL NO_CLI
  HAVE_BUILTIN_BSWAP16=1 HAVE_BUILTIN_BSWAP32=1 HAVE_C99_VARIADIC_MACROS=1 HAVE_FLOORF=1 HAVE_GETTIMEOFDAY=1
  HAVE_STDINT_H=1 HAVE_SYS_TIME_H=1 IMPROVED_SAVESTATES CELL_ASYNC=1 HAVE_THREADS=1 USE_CACHE=1
  ARCH_IS_LINUX=1 HAVE_SYS_PARAM_H GIT_VERSION=" ${MIMAS_GIT}")
target_compile_options(mimas_libretro PRIVATE -ffast-math -funroll-loops
  $<$<CONFIG:Release>:-O3> $<$<CONFIG:RelWithDebInfo>:-O3>
  $<$<COMPILE_LANGUAGE:C>:-Wno-implicit-function-declaration -Wno-incompatible-pointer-types -Wno-int-conversion>)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|i.86")
  target_compile_options(mimas_libretro PRIVATE -msse -mfpmath=sse)
endif()
find_package(Threads REQUIRED)
if(WIN32)
  # mimas_libretro.dll : seules les fonctions RETRO_API (dllexport) sont exportées ; bibliothèques
  # de MinGW liées en statique pour que la DLL ne dépende que de Windows.
  target_compile_definitions(mimas_libretro PRIVATE FLAC__NO_UTF8_IO HAVE_FSEEKO)
  target_link_options(mimas_libretro PRIVATE -Wl,--no-undefined -static -static-libgcc -static-libstdc++)
  target_link_libraries(mimas_libretro PRIVATE -Wl,-Bstatic stdc++ winpthread -Wl,-Bdynamic)
else()
  target_link_options(mimas_libretro PRIVATE -Wl,--no-undefined -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/link.T)
  target_link_libraries(mimas_libretro PRIVATE Threads::Threads m atomic)
endif()
