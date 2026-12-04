# Frontaux libretro de Kronos : outil de test sans fenêtre (et plus tard l'interface autonome).
cmake_minimum_required(VERSION 3.20)
project(kronos_frontend LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(LIBRETRO_INCLUDE ${CMAKE_CURRENT_SOURCE_DIR}/../yabause/src/libretro/libretro-common/include)

find_library(EGL_LIB EGL REQUIRED)

add_executable(kronos-run test/kronos_run.cpp)
target_include_directories(kronos-run PRIVATE ${LIBRETRO_INCLUDE})
target_link_libraries(kronos-run PRIVATE ${EGL_LIB} ${CMAKE_DL_LIBS})
target_compile_options(kronos-run PRIVATE -Wall -Wextra)
