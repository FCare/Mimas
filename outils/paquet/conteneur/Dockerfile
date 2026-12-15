# Environnement de construction du paquet .deb de Kronos sur une Ubuntu donnée
# (outils/paquet/conteneur.sh). Les en-têtes de développement listés décident des dorsaux
# que SDL3 (lié en statique) sait ouvrir à l'exécution : X11, Wayland, PipeWire, PulseAudio, ALSA…
ARG UBUNTU=24.04
FROM ubuntu:${UBUNTU}
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build git ca-certificates pkg-config python3 \
      dpkg-dev fakeroot file binutils \
      libvulkan-dev \
      libx11-dev libxext-dev libxcursor-dev libxi-dev libxrandr-dev libxfixes-dev libxss-dev \
      libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl-dev \
      libpipewire-0.3-dev libpulse-dev libasound2-dev libudev-dev libdbus-1-dev \
      libdrm-dev libgbm-dev libusb-1.0-0-dev \
    && rm -rf /var/lib/apt/lists/*
# En-têtes Vulkan récents (le code utilise des extensions plus jeunes que libvulkan-dev de ces
# Ubuntu) ; la bibliothèque libvulkan1 reste celle du système, l'ABI est compatible.
RUN git clone -q --depth 1 -b vulkan-sdk-1.4.304.0 https://github.com/KhronosGroup/Vulkan-Headers /tmp/vh \
    && cmake -S /tmp/vh -B /tmp/vh/b -DVULKAN_HEADERS_ENABLE_MODULE=OFF >/dev/null \
    && cmake --install /tmp/vh/b >/dev/null && rm -rf /tmp/vh \
    && grep -q VK_PRESENT_MODE_FIFO_LATEST_READY_EXT /usr/local/include/vulkan/vulkan_core.h
