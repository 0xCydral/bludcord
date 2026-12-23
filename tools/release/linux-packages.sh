#!/bin/sh
# What Ubuntu 24.04 needs to build bludcord for others: run as root.
set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends \
    build-essential clang-20 lld-20 cmake meson ninja-build nasm pkg-config curl ca-certificates unzip xz-utils zstd patchelf git python3 \
    libwayland-dev libxkbcommon-dev libxcb1-dev libxcb-randr0-dev libfreetype-dev libharfbuzz-dev libfontconfig-dev libdbus-1-dev \
    libopus-dev libsodium-dev libssl-dev libabsl-dev libpulse-dev libpipewire-0.3-dev libsystemd-dev zlib1g-dev \
    xvfb fonts-noto-color-emoji fonts-dejavu-core mesa-vulkan-drivers >/dev/null
