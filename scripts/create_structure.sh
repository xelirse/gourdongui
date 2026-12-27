#!/usr/bin/env bash
# ============================================================================
#  create_structure.sh
#  Crea la estructura de carpetas y archivos vacíos de primecount-gui.
#  Uso:  ./create_structure.sh [directorio_destino]
#  Por defecto: ./primecount_gui
# ============================================================================

set -euo pipefail

# ---------------------------------------------------------------------------
# Configuración
# ---------------------------------------------------------------------------
PROJECT_NAME="primecount_gui"
DEST="${1:-$PROJECT_NAME}"

# Colores (si la terminal los soporta)
if [ -t 1 ]; then
    GREEN='\033[0;32m'
    BLUE='\033[0;34m'
    YELLOW='\033[0;33m'
    RED='\033[0;31m'
    RESET='\033[0m'
else
    GREEN=''; BLUE=''; YELLOW=''; RED=''; RESET=''
fi

# Contadores
DIR_COUNT=0
FILE_COUNT=0

# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------
mkcd() {
    local d="$1"
    if [ ! -d "$d" ]; then
        mkdir -p "$d"
        echo -e "  ${BLUE}[DIR]${RESET}  $d"
        DIR_COUNT=$((DIR_COUNT + 1))
    fi
}

mkfile() {
    local f="$1"
    local dir
    dir="$(dirname "$f")"
    [ -d "$dir" ] || mkdir -p "$dir"
    if [ ! -e "$f" ]; then
        : > "$f"
        echo -e "  ${GREEN}[FILE]${RESET} $f"
        FILE_COUNT=$((FILE_COUNT + 1))
    fi
}

# ---------------------------------------------------------------------------
# Crear directorio raíz
# ---------------------------------------------------------------------------
if [ -e "$DEST" ]; then
    echo -e "${YELLOW}AVISO:${RESET} '$DEST' ya existe. Se añadirán solo los elementos faltantes."
else
    echo -e "${BLUE}Creando proyecto en:${RESET} $DEST"
fi

mkcd "$DEST"

# ---------------------------------------------------------------------------
# 1. Directorios
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== Directorios ==${RESET}"

mkcd "$DEST/scripts"
mkcd "$DEST/src"
mkcd "$DEST/src/core"
mkcd "$DEST/src/ui"
mkcd "$DEST/src/session"
mkcd "$DEST/src/util"
mkcd "$DEST/include"
mkcd "$DEST/assets"
mkcd "$DEST/assets/fonts"
mkcd "$DEST/tests"
mkcd "$DEST/third_party"
mkcd "$DEST/third_party/libbf"
mkcd "$DEST/third_party/cJSON"
mkcd "$DEST/sessions"
mkcd "$DEST/build"

# ---------------------------------------------------------------------------
# 2. Archivos de nivel raíz
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== Archivos raíz ==${RESET}"

mkfile "$DEST/Makefile"
mkfile "$DEST/README.md"
mkfile "$DEST/LICENSE"
mkfile "$DEST/.gitignore"

# ---------------------------------------------------------------------------
# 3. Scripts
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== Scripts ==${RESET}"

mkfile "$DEST/scripts/setup.sh"
mkfile "$DEST/scripts/build.sh"
mkfile "$DEST/scripts/run.sh"
mkfile "$DEST/scripts/clean.sh"
mkfile "$DEST/scripts/create_structure.sh"

# ---------------------------------------------------------------------------
# 4. Cabecera pública
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== include ==${RESET}"

mkfile "$DEST/include/primecount_gui.h"

# ---------------------------------------------------------------------------
# 5. Código fuente principal
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== src (raíz) ==${RESET}"

mkfile "$DEST/src/main.c"
mkfile "$DEST/src/app.h"
mkfile "$DEST/src/app.c"

# ---------------------------------------------------------------------------
# 6. Core (algoritmo de Gourdon y utilidades bigint/bigfloat)
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== src/core ==${RESET}"

mkfile "$DEST/src/core/gourdon.h"
mkfile "$DEST/src/core/gourdon.c"
mkfile "$DEST/src/core/sieve.h"
mkfile "$DEST/src/core/sieve.c"
mkfile "$DEST/src/core/phi.h"
mkfile "$DEST/src/core/phi.c"
mkfile "$DEST/src/core/bigint_utils.h"
mkfile "$DEST/src/core/bigint_utils.c"
mkfile "$DEST/src/core/bigfloat_utils.h"
mkfile "$DEST/src/core/bigfloat_utils.c"

# ---------------------------------------------------------------------------
# 7. UI (SDL2)
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== src/ui ==${RESET}"

mkfile "$DEST/src/ui/ui.h"
mkfile "$DEST/src/ui/ui.c"
mkfile "$DEST/src/ui/input_field.h"
mkfile "$DEST/src/ui/input_field.c"
mkfile "$DEST/src/ui/progress_bar.h"
mkfile "$DEST/src/ui/progress_bar.c"
mkfile "$DEST/src/ui/button.h"
mkfile "$DEST/src/ui/button.c"

# ---------------------------------------------------------------------------
# 8. Sesión (guardar/cargar)
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== src/session ==${RESET}"

mkfile "$DEST/src/session/session.h"
mkfile "$DEST/src/session/session.c"
mkfile "$DEST/src/session/checkpoint.h"
mkfile "$DEST/src/session/checkpoint.c"

# ---------------------------------------------------------------------------
# 9. Utilidades
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== src/util ==${RESET}"

mkfile "$DEST/src/util/logger.h"
mkfile "$DEST/src/util/logger.c"
mkfile "$DEST/src/util/timer.h"
mkfile "$DEST/src/util/timer.c"

# ---------------------------------------------------------------------------
# 10. Tests
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== tests ==${RESET}"

mkfile "$DEST/tests/test_bigint.c"
mkfile "$DEST/tests/test_sieve.c"
mkfile "$DEST/tests/test_session.c"

# ---------------------------------------------------------------------------
# 11. Terceros (archivos vacíos que se reemplazarán con git clone)
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== third_party ==${RESET}"

mkfile "$DEST/third_party/libbf/libbf.c"
mkfile "$DEST/third_party/libbf/libbf.h"
mkfile "$DEST/third_party/libbf/cutils.c"
mkfile "$DEST/third_party/libbf/cutils.h"

mkfile "$DEST/third_party/cJSON/cJSON.c"
mkfile "$DEST/third_party/cJSON/cJSON.h"

# ---------------------------------------------------------------------------
# 12. Assets (fuente placeholder)
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== assets ==${RESET}"

# Nota: DejaVuSans.ttf es binario; no lo creamos vacío. Solo un README.
mkfile "$DEST/assets/fonts/README.md"

# ---------------------------------------------------------------------------
# 13. Permisos ejecutables en scripts
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== Permisos ==${RESET}"

for s in "$DEST"/scripts/*.sh; do
    if [ -f "$s" ]; then
        chmod +x "$s"
        echo -e "  ${GREEN}[chmod +x]${RESET} $s"
    fi
done

# ---------------------------------------------------------------------------
# 14. .gitkeep en directorios vacíos que Git debe preservar
# ---------------------------------------------------------------------------
echo -e "\n${BLUE}== .gitkeep ==${RESET}"

mkfile "$DEST/sessions/.gitkeep"
mkfile "$DEST/build/.gitkeep"

# ---------------------------------------------------------------------------
# 15. Resumen final
# ---------------------------------------------------------------------------
echo
echo -e "${GREEN}============================================${RESET}"
echo -e "${GREEN} Estructura creada correctamente${RESET}"
echo -e "${GREEN}============================================${RESET}"
echo -e "  Directorio : ${BLUE}$DEST${RESET}"
echo -e "  Carpetas   : $DIR_COUNT nuevas"
echo -e "  Archivos   : $FILE_COUNT nuevos"
echo

# ---------------------------------------------------------------------------
# 16. Listado de archivos vacíos (0 bytes) pendientes de rellenar
# ---------------------------------------------------------------------------
echo -e "${BLUE}== Archivos vacíos (0 bytes) ==${RESET}"
echo -e "  (excluyendo .gitkeep, que son intencionalmente vacíos)"
echo

EMPTY_COUNT=0
EMPTY_LIST=()

# Busca todos los archivos regulares con tamaño 0 en $DEST,
# excluye .git/ y los .gitkeep.
while IFS= read -r -d '' f; do
    rel="${f#$DEST/}"
    EMPTY_LIST+=("$rel")
    echo -e "  ${YELLOW}[EMPTY]${RESET} $rel"
    EMPTY_COUNT=$((EMPTY_COUNT + 1))
done < <(find "$DEST" -type f -size 0 \
            -not -path '*/.git/*' \
            -not -name '.gitkeep' \
            -print0 | sort -z)

echo
if [ "$EMPTY_COUNT" -eq 0 ]; then
    echo -e "  ${GREEN}No hay archivos vacíos pendientes.${RESET}"
else
    echo -e "  ${YELLOW}Total de archivos vacíos:${RESET} $EMPTY_COUNT"
fi
echo

# ---------------------------------------------------------------------------
# 17. Siguientes pasos
# ---------------------------------------------------------------------------
echo -e "Siguientes pasos:"
echo -e "  1) ${YELLOW}cd $DEST${RESET}"
echo -e "  2) Rellena los contenidos de los archivos listados arriba"
echo -e "  3) ${YELLOW}./scripts/setup.sh${RESET}   # instala SDL2, GMP, clona libbf/cJSON"
echo -e "  4) ${YELLOW}./scripts/build.sh${RESET}   # compila"
echo -e "  5) ${YELLOW}./scripts/run.sh${RESET}     # ejecuta"
echo
