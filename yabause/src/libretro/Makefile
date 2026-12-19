# Cœur libretro de Janus.
#
# Le cœur se construit avec CMake (CMakeLists.txt de ce dossier) : le rendu est en Vulkan
# et ses dépendances (volk, glslang) sont récupérées par CMake. Ce Makefile ne fait
# qu'appeler CMake, pour les chaînes de construction qui lancent `make` ici.
#   make            construit janus_libretro.so dans ce dossier
#   make clean
BUILD ?= build

all:
	cmake -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=Release
	cmake --build $(BUILD) --parallel
	cp $(BUILD)/janus_libretro.so .

clean:
	rm -rf $(BUILD) janus_libretro.so

.PHONY: all clean
