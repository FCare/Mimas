# Frontaux libretro de Kronos : outil de test sans fenêtre et interface autonome.
cmake_minimum_required(VERSION 3.20)
project(kronos_frontend LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(LIBRETRO_INCLUDE ${CMAKE_CURRENT_SOURCE_DIR}/../yabause/src/libretro/libretro-common/include)

option(KRONOS_BUILD_APP "Construire l'interface autonome (télécharge SDL3 et Dear ImGui)" ON)

find_package(Vulkan REQUIRED)
add_library(libretro_host STATIC host/libretro_host.cpp host/vulkan_host.cpp host/partie.cpp)
target_include_directories(libretro_host PUBLIC ${LIBRETRO_INCLUDE} ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(libretro_host PUBLIC ${CMAKE_DL_LIBS} Vulkan::Vulkan)
target_compile_options(libretro_host PRIVATE -Wall -Wextra -Wno-missing-field-initializers)

# kronos-run lit l'en-tête des sauvegardes d'état sans le cœur (--state-info).
set(KRONOS_STATE ${CMAKE_CURRENT_SOURCE_DIR}/../yabause/src/sys/state)
add_executable(kronos-run test/kronos_run.cpp ${KRONOS_STATE}/src/savestate_info.c)
target_include_directories(kronos-run PRIVATE ${KRONOS_STATE}/include)
target_link_libraries(kronos-run PRIVATE libretro_host Vulkan::Vulkan)
target_compile_options(kronos-run PRIVATE -Wall -Wextra)

if(KRONOS_BUILD_APP)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG release-3.2.28 GIT_SHALLOW TRUE)
  FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.92.5 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(SDL3 imgui)

  add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp)
  target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_link_libraries(imgui PUBLIC SDL3::SDL3-static Vulkan::Vulkan)

  add_executable(kronos app/main.cpp app/settings.cpp app/vk_display.cpp app/input.cpp app/input_ui.cpp app/latence.cpp)
  target_link_libraries(kronos PRIVATE libretro_host imgui)
  target_compile_options(kronos PRIVATE -Wall -Wextra)

  # Test des manettes sans fenêtre ni matériel (manettes virtuelles de SDL).
  add_executable(test-manettes test/test_manettes.cpp app/input.cpp)
  target_include_directories(test-manettes PRIVATE ${LIBRETRO_INCLUDE} ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(test-manettes PRIVATE SDL3::SDL3-static)
  target_compile_options(test-manettes PRIVATE -Wall -Wextra)
endif()
