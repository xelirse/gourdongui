#!/usr/bin/env bash
# Compila el proyecto. Uso: ./scripts/build.sh [debug]
set -euo pipefail
cd "$(dirname "$0")/.."

if [ "${1:-}" = "debug" ]; then
    echo "==> Compilando en modo DEBUG..."
    make DEBUG=1 -j"$(nproc)"
else
    echo "==> Compilando en modo RELEASE..."
    make -j"$(nproc)"
fi

echo "==> Binario: build/bin/primecount_gui"
