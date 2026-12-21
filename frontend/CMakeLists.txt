# Frontaux libretro de Mimas : outil de test sans fenêtre et interface autonome.
cmake_minimum_required(VERSION 3.20)
project(mimas_frontend LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(LIBRETRO_INCLUDE ${CMAKE_CURRENT_SOURCE_DIR}/../yabause/src/libretro/libretro-common/include)

option(MIMAS_BUILD_APP "Construire l'interface autonome (télécharge SDL3 et Dear ImGui)" ON)

if(WIN32)
  # MinGW (outils/windows/construire.sh) : mimas-run seul, pour essayer mimas_libretro.dll.
  # En-têtes Vulkan téléchargés, bibliothèque d'importation de vulkan-1.dll faite par dlltool.
  set(MIMAS_BUILD_APP OFF)
  include(FetchContent)
  FetchContent_Declare(vulkan_headers GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
                       GIT_TAG vulkan-sdk-1.4.304.0 GIT_SHALLOW TRUE)
  FetchContent_Populate(vulkan_headers)
  set(VULKAN_IMPLIB ${CMAKE_CURRENT_BINARY_DIR}/libvulkan-1.a)
  add_custom_command(OUTPUT ${VULKAN_IMPLIB}
    COMMAND ${CMAKE_DLLTOOL} -d ${CMAKE_CURRENT_SOURCE_DIR}/../outils/windows/vulkan-1.def -l ${VULKAN_IMPLIB}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../outils/windows/vulkan-1.def)
  add_custom_target(vulkan_implib DEPENDS ${VULKAN_IMPLIB})
  add_library(Vulkan::Vulkan INTERFACE IMPORTED)
  target_include_directories(Vulkan::Vulkan INTERFACE ${vulkan_headers_SOURCE_DIR}/include)
  target_link_libraries(Vulkan::Vulkan INTERFACE ${VULKAN_IMPLIB})
else()
  find_package(Vulkan REQUIRED)
endif()
add_library(libretro_host STATIC host/libretro_host.cpp host/vulkan_host.cpp host/partie.cpp)
target_include_directories(libretro_host PUBLIC ${LIBRETRO_INCLUDE} ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(libretro_host PUBLIC ${CMAKE_DL_LIBS} Vulkan::Vulkan)
target_compile_options(libretro_host PRIVATE -Wall -Wextra -Wno-missing-field-initializers)

# mimas-run lit l'en-tête des sauvegardes d'état sans le cœur (--state-info).
set(MIMAS_STATE ${CMAKE_CURRENT_SOURCE_DIR}/../yabause/src/sys/state)
add_executable(mimas-run test/mimas_run.cpp ${MIMAS_STATE}/src/savestate_info.c)
target_include_directories(mimas-run PRIVATE ${MIMAS_STATE}/include)
target_link_libraries(mimas-run PRIVATE libretro_host Vulkan::Vulkan)
target_compile_options(mimas-run PRIVATE -Wall -Wextra)
if(WIN32)
  add_dependencies(libretro_host vulkan_implib)
  target_link_options(mimas-run PRIVATE -static -static-libgcc -static-libstdc++)
else()
# kronos-run : ancien nom, gardé pour les scripts des autres projets (lien vers mimas-run)
add_custom_command(TARGET mimas-run POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E create_symlink mimas-run ${CMAKE_CURRENT_BINARY_DIR}/kronos-run)
endif()

if(MIMAS_BUILD_APP)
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

  add_executable(mimas app/main.cpp app/settings.cpp app/vk_display.cpp app/input.cpp app/input_ui.cpp app/latence.cpp)
  target_link_libraries(mimas PRIVATE libretro_host imgui)
  target_compile_options(mimas PRIVATE -Wall -Wextra)

  # Test des manettes sans fenêtre ni matériel (manettes virtuelles de SDL).
  add_executable(test-manettes test/test_manettes.cpp app/input.cpp)
  target_include_directories(test-manettes PRIVATE ${LIBRETRO_INCLUDE} ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(test-manettes PRIVATE SDL3::SDL3-static)
  target_compile_options(test-manettes PRIVATE -Wall -Wextra)
endif()
