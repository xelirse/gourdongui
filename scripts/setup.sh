#!/usr/bin/env bash
# Instala dependencias del sistema. Soporta Debian/Ubuntu, Fedora y Arch.
set -euo pipefail

echo "==> Detectando distribución..."
if   command -v apt-get >/dev/null 2>&1; then
    PKG_MGR=apt
elif command -v dnf     >/dev/null 2>&1; then
    PKG_MGR=dnf
elif command -v pacman  >/dev/null 2>&1; then
    PKG_MGR=pacman
else
    echo "Distribución no soportada. Instala manualmente:"
    echo "  SDL2, SDL2_ttf, GMP, pkg-config, gcc, make"
    exit 1
fi

echo "==> Instalando dependencias con $PKG_MGR..."
case "$PKG_MGR" in
    apt)
        sudo apt-get update
        sudo apt-get install -y \
            build-essential pkg-config \
            libsdl2-dev libsdl2-ttf-dev \
            libgmp-dev git
        ;;
    dnf)
        sudo dnf install -y \
            gcc make pkgconf-pkg-config \
            SDL2-devel SDL2_ttf-devel \
            gmp-devel git
        ;;
    pacman)
        sudo pacman -Sy --noconfirm \
            base-devel pkgconf \
            sdl2 sdl2_ttf \
            gmp git
        ;;
esac

echo "==> Clonando dependencias de terceros..."
mkdir -p third_party

if [ ! -d third_party/libbf ]; then
    git clone --depth 1 https://github.com/Bellard/libbf.git third_party/libbf
fi

if [ ! -d third_party/cJSON ]; then
    git clone --depth 1 https://github.com/DaveGamble/cJSON.git third_party/cJSON
fi

echo "==> Listo. Ejecuta ./scripts/build.sh"
