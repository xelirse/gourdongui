#!/usr/bin/env bash
# Ejecuta el binario. Uso: ./scripts/run.sh [args...]
set -euo pipefail
cd "$(dirname "$0")/.."

if [ ! -x build/bin/primecount-gui ]; then
    echo "El binario no existe. Compila primero:"
    echo "  ./scripts/build.sh"
    exit 1
fi

exec ./build/bin/primecount-gui "$@"
