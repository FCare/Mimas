# Partie native de l'application Android (libmimas_app.so) : hôte libretro commun, affichage Vulkan, son AAudio.
# Construite par outils/android/construire-apk.sh ; le cœur (libmimas_libretro.so) est chargé par dlopen.
cmake_minimum_required(VERSION 3.20)
project(mimas_app LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(FRONTAL ${CMAKE_CURRENT_SOURCE_DIR}/../..)
add_library(mimas_app SHARED application.cpp affichage.cpp son.cpp fichiers.cpp rythme.cpp
  ${FRONTAL}/host/libretro_host.cpp ${FRONTAL}/host/vulkan_host.cpp)
target_include_directories(mimas_app PRIVATE ${FRONTAL} ${FRONTAL}/../yabause/src/libretro/libretro-common/include)
target_compile_definitions(mimas_app PRIVATE VK_USE_PLATFORM_ANDROID_KHR)
target_compile_options(mimas_app PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_options(mimas_app PRIVATE -Wl,--no-undefined)
target_link_libraries(mimas_app PRIVATE android aaudio vulkan log dl)
