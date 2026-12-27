#!/usr/bin/env bash
# Elimina todos los artefactos de compilación.
set -euo pipefail
cd "$(dirname "$0")/.."
make clean
echo "==> Limpieza completa."
