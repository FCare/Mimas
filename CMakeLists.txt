# Kronos modernisé : cœur libretro et frontaux.
#   cmake -S . -B build -G Ninja && cmake --build build
cmake_minimum_required(VERSION 3.20)
project(kronos C CXX)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
add_subdirectory(yabause/src/libretro)
add_subdirectory(frontend)
