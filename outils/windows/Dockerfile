# Image de compilation croisée du cœur libretro pour Windows (outils/windows/construire.sh)
FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
      gcc-mingw-w64-x86-64-posix g++-mingw-w64-x86-64-posix mingw-w64-tools \
      cmake ninja-build git python3 ca-certificates make \
    && rm -rf /var/lib/apt/lists/*
