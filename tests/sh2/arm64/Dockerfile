# Compilateur croisé ARM64 et qemu en mode utilisateur, pour lancer le banc SH-2 sur ARM64
# sans téléphone (voir ../arm64.sh).
FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends qemu-user gcc-aarch64-linux-gnu libc6-dev-arm64-cross make && rm -rf /var/lib/apt/lists/*
