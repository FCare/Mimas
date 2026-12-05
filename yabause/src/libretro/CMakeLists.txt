# Cœur libretro de Kronos (kronos_libretro.so), construit par CMake.
#
# Même liste de sources et mêmes options que Makefile/Makefile.common, gardés pour
# les chaînes de construction libretro (buildbot, Android.mk). Une source ajoutée
# d'un côté doit l'être de l'autre.
cmake_minimum_required(VERSION 3.20)
project(kronos_libretro C CXX)

set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(RETRO ${CMAKE_CURRENT_SOURCE_DIR}/libretro-common)
set(CHDR ${SRC}/tools/libchdr)
set(LZMA ${CHDR}/deps/lzma-16.04)
set(FLAC ${CHDR}/deps/flac-1.3.2)
set(ZLIB ${CHDR}/deps/zlib-1.2.11)
set(MUSASHI ${SRC}/core/m68k/musashi)

# Génération des gestionnaires d'instructions du 68000 (Musashi).
set(MUSASHI_GEN ${CMAKE_CURRENT_BINARY_DIR}/musashi)
add_executable(m68kmake ${MUSASHI}/m68kmake.c)
set(MUSASHI_OUT ${MUSASHI_GEN}/m68kops.h ${MUSASHI_GEN}/m68kops.c ${MUSASHI_GEN}/m68kopac.c
                ${MUSASHI_GEN}/m68kopdm.c ${MUSASHI_GEN}/m68kopnz.c)
add_custom_command(OUTPUT ${MUSASHI_OUT}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${MUSASHI_GEN}
  COMMAND m68kmake ${MUSASHI_GEN}/ ${MUSASHI}/m68k_in.c
  DEPENDS m68kmake ${MUSASHI}/m68k_in.c
  COMMENT "Génération du 68000 Musashi")

set(SOURCES
  ${SRC}/core/osd/src/osdcore.c
  ${SRC}/sys/bios/src/bios.c
  ${SRC}/core/cd/libretro/cd-libretro.c
  ${SRC}/utils/src/cheat.c
  ${SRC}/utils/src/db.c
  ${SRC}/sys/memory/src/cs0.c
  ${SRC}/sys/memory/src/cs1.c
  ${SRC}/sys/memory/src/cs2.c
  ${SRC}/sys/memory/src/decrypt.c
  ${SRC}/sys/memory/src/eeprom.c
  ${SRC}/utils/src/error.c
  ${SRC}/utils/src/gameinfo.c
  ${SRC}/utils/src/japmodem.c
  ${SRC}/tools/junzip/junzip.c
  ${SRC}/sys/memory/src/memory.c
  ${SRC}/ctrl/src/movie.c
  ${SRC}/utils/src/netlink.c
  ${SRC}/core/peripheral/common/peripheral.c
  ${SRC}/sys/scsp/src/scspdsp.c
  ${SRC}/sys/scsp/src/scsp.c
  ${SRC}/sys/scu/src/scu.c
  ${SRC}/sys/scu/src/scudsp.c
  ${SRC}/sys/sh2/src/sh2core.c
  ${SRC}/sys/smpc/src/smpc.c
  ${SRC}/ctrl/src/stv.c
  ${SRC}/core/m68k/m68kcore.c
  ${SRC}/core/sh2/sh2_kronos/src/sh2int.c
  ${SRC}/core/sh2/sh2_kronos/src/sh2dyn.c
  ${SRC}/core/sh2/sh2_kronos/src/sh2_opcodes.c
  ${SRC}/core/video/opengl/core/src/vidogl.c
  ${SRC}/core/video/opengl/core/src/yglcache.c
  ${SRC}/core/video/opengl/compute_shader/src/vidcs.c
  ${SRC}/core/video/opengl/common/src/commongl.c
  ${SRC}/core/video/opengl/common/src/ogl_shader.c
  ${SRC}/core/video/opengl/compute_shader/src/yglcs.c
  ${SRC}/core/video/opengl/common/src/upscale_shader.c
  ${SRC}/core/sound/dummy/snddummy.c
  ${SRC}/sys/vdp1/src/vdp1.c
  ${SRC}/core/video/opengl/compute_shader/src/vdp1_compute.c
  ${SRC}/sys/vdp2/src/vdp2.c
  ${SRC}/core/video/opengl/common/src/common_glshader.c
  ${SRC}/core/video/opengl/common/src/vidshared.c
  ${SRC}/ctrl/src/yabause.c
  ${SRC}/core/video/opengl/common/src/rbg_compute.cpp
  ${SRC}/core/m68k/musashi/m68kcpu.c
  ${SRC}/core/m68k/m68kmusashi.c
  ${SRC}/ctrl/threads/thr-linux.c
  ${MUSASHI_OUT}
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
  ${RETRO}/glsm/glsm.c
  ${RETRO}/glsym/rglgen.c
  ${RETRO}/glsym/glsym_gl.c
  ${CMAKE_CURRENT_SOURCE_DIR}/glsym_private.c
  ${CMAKE_CURRENT_SOURCE_DIR}/libretro.c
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
  ${ZLIB}/crc32.c
  ${ZLIB}/inffast.c
  ${ZLIB}/inflate.c
  ${ZLIB}/inftrees.c
  ${ZLIB}/zutil.c
)

# Rendu Vulkan : volk (chargement des fonctions) et glslang (GLSL vers SPIR-V à l'exécution).
# Le Makefile libretro construit pour l'instant sans Vulkan (HAVE_VULKAN absent). À FAIRE.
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
foreach(t glslang glslang-default-resource-limits SPIRV MachineIndependent GenericCodeGen OSDependent volk)
  if(TARGET ${t})
    set_target_properties(${t} PROPERTIES POSITION_INDEPENDENT_CODE ON)
  endif()
endforeach()

list(APPEND SOURCES
  ${SRC}/core/video/renderer.c
  ${SRC}/core/video/common/ygl_quads.c
  ${SRC}/core/video/vulkan/vk_core.c
  ${SRC}/core/video/vulkan/vidvk.c
  ${SRC}/core/video/vulkan/vidcs_vk.c
  ${SRC}/core/video/vulkan/vk_backend.c
  ${SRC}/core/video/vulkan/vdp1_compute_vk.c
  ${SRC}/core/video/vulkan/vk_vdp1.c
  ${SRC}/core/video/vulkan/rbg_compute_vk.cpp
  ${SRC}/core/video/vulkan/vk_rbg.c
  ${SRC}/core/video/vulkan/vk_vdp2_snap.c
  ${SRC}/core/video/vulkan/vk_vdp1_fil.c)

add_library(kronos_libretro MODULE ${SOURCES})
target_link_libraries(kronos_libretro PRIVATE volk glslang glslang-default-resource-limits)
set_target_properties(kronos_libretro PROPERTIES PREFIX "" OUTPUT_NAME kronos_libretro)
target_include_directories(kronos_libretro PRIVATE
  ${MUSASHI_GEN} ${CMAKE_CURRENT_SOURCE_DIR} ${SRC}
  ${SRC}/sys/bios/include ${SRC}/sys/vdp1/include ${SRC}/sys/vdp2/include ${SRC}/sys/sh2/include
  ${SRC}/sys/memory/include ${SRC}/sys/smpc/include ${SRC}/sys/scsp/include ${SRC}/sys/scu/include
  ${SRC}/core/video/opengl/core/include ${SRC}/core/video/opengl/compute_shader/include
  ${SRC}/core/video/opengl/common/include ${SRC}/core/video/soft ${SRC}/core/sh2/sh2_kronos/include
  ${SRC}/core/video ${SRC}/core/video/vulkan ${SRC}/core/video/common
  ${SRC}/core/peripheral/common ${SRC}/core/net ${SRC}/core/net/linux ${SRC}/core/m68k ${SRC}/core/osd/include
  ${SRC}/utils/include ${SRC}/tools/junzip ${SRC}/ctrl/include ${SRC}/ctrl/threads ${SRC}/ctrl/threads/linux
  ${RETRO}/include ${MUSASHI} ${CHDR}/src ${LZMA}/C ${CHDR}/deps/crypto ${FLAC}/include ${FLAC}/src/libFLAC/include ${ZLIB})

execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                OUTPUT_VARIABLE KRONOS_GIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
target_compile_definitions(kronos_libretro PRIVATE
  __LIBRETRO__ HAVE_LIBGL VERSION="2.7.0" HAVE_LROUND _7ZIP_ST FLAC__HAS_OGG=0 FLAC__NO_DLL NO_CLI
  HAVE_BUILTIN_BSWAP16=1 HAVE_BUILTIN_BSWAP32=1 HAVE_C99_VARIADIC_MACROS=1 HAVE_FLOORF=1 HAVE_GETTIMEOFDAY=1
  HAVE_STDINT_H=1 HAVE_SYS_TIME_H=1 IMPROVED_SAVESTATES HAVE_GLSYM_PRIVATE CELL_ASYNC=1 HAVE_THREADS=1 USE_CACHE=1
  _OGL3_ ARCH_IS_LINUX=1 HAVE_SYS_PARAM_H HAVE_VULKAN GIT_VERSION=" ${KRONOS_GIT}")
target_compile_options(kronos_libretro PRIVATE -ffast-math -funroll-loops
  $<$<CONFIG:Release>:-O3> $<$<CONFIG:RelWithDebInfo>:-O3>
  $<$<COMPILE_LANGUAGE:C>:-Wno-implicit-function-declaration -Wno-incompatible-pointer-types -Wno-int-conversion>)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|i.86")
  target_compile_options(kronos_libretro PRIVATE -msse -mfpmath=sse)
endif()
target_link_options(kronos_libretro PRIVATE -Wl,--no-undefined -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/link.T)
find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)
target_link_libraries(kronos_libretro PRIVATE OpenGL::GL Threads::Threads m atomic)
