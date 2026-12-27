# ============================================================================
#  primecount_gui — Makefile
# ----------------------------------------------------------------------------
#  Uso:
#    make                compila (release) → build/bin/primecount_gui
#    make DEBUG=1        compila con -g -O0
#    make run            compila y ejecuta la GUI
#    make run ARGS=...   ejecuta pasando argumentos
#    make test           compila y ejecuta todos los tests
#    make clean          borra build/
#    make distclean      borra build/ y third_party/{libbf,cJSON}
#    make deps           fuerza la verificación/descarga de terceros
#    make install        instala en $$PREFIX (def. /usr/local)
#    make uninstall      desinstala
#    make help           muestra esta ayuda
# ============================================================================

# --- Proyecto ---------------------------------------------------------------
PROJECT      := primecount_gui
VERSION      := 0.1.0

# --- Herramientas -----------------------------------------------------------
CC           ?= gcc
PKG_CONFIG   ?= pkg-config

# --- Directorios ------------------------------------------------------------
SRC_DIR      := src
INC_DIR      := include
TEST_DIR     := tests
THIRD_PARTY  := third_party
BUILD_DIR    := build
OBJ_DIR      := $(BUILD_DIR)/obj
BIN_DIR      := $(BUILD_DIR)/bin

TARGET       := $(BIN_DIR)/$(PROJECT)

# --- Terceros ---------------------------------------------------------------
LIBBF_DIR    := $(THIRD_PARTY)/libbf
CJSON_DIR    := $(THIRD_PARTY)/cJSON

LIBBF_SRCS   := $(LIBBF_DIR)/libbf.c $(LIBBF_DIR)/cutils.c
CJSON_SRCS   := $(CJSON_DIR)/cJSON.c

# --- Fuentes propias --------------------------------------------------------
SRCS         := $(shell find $(SRC_DIR) -name '*.c' -type f 2>/dev/null | sort)
OBJS         := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/src/%.o,$(SRCS))
DEPS         := $(OBJS:.o=.d)

# --- Objetos de terceros ----------------------------------------------------
LIBBF_OBJS   := $(patsubst $(THIRD_PARTY)/%.c,$(OBJ_DIR)/$(THIRD_PARTY)/%.o,$(LIBBF_SRCS))
CJSON_OBJS   := $(patsubst $(THIRD_PARTY)/%.c,$(OBJ_DIR)/$(THIRD_PARTY)/%.o,$(CJSON_SRCS))
THIRD_OBJS   := $(LIBBF_OBJS) $(CJSON_OBJS)
ALL_OBJS     := $(OBJS) $(THIRD_OBJS)

# --- Flags (pkg-config) -----------------------------------------------------
SDL_CFLAGS   := $(shell $(PKG_CONFIG) --cflags sdl2 SDL2_ttf 2>/dev/null)
SDL_LIBS     := $(shell $(PKG_CONFIG) --libs   sdl2 SDL2_ttf 2>/dev/null)
GMP_CFLAGS   := $(shell $(PKG_CONFIG) --cflags gmp 2>/dev/null)
GMP_LIBS     := $(shell $(PKG_CONFIG) --libs   gmp 2>/dev/null)

# --- Flags del compilador ---------------------------------------------------
CFLAGS       := -Wall -Wextra -Wpedantic -std=c11 \
                -I$(INC_DIR) -I$(SRC_DIR) \
                -I$(LIBBF_DIR) -I$(CJSON_DIR) \
                $(SDL_CFLAGS) $(GMP_CFLAGS) \
                -D_GNU_SOURCE -D_DEFAULT_SOURCE

LDFLAGS      := -lm -lpthread
LDLIBS       := $(SDL_LIBS) $(GMP_LIBS)

ifeq ($(DEBUG),1)
  CFLAGS     += -g -O0 -DDEBUG
  LDFLAGS    += -g
else
  CFLAGS     += -O2 -DNDEBUG
endif

# --- Colores ----------------------------------------------------------------
ifneq (,$(findstring xterm,$(TERM)))
  C_INFO  := \033[0;36m
  C_OK    := \033[0;32m
  C_WARN  := \033[0;33m
  C_ERR   := \033[0;31m
  C_RST   := \033[0m
else
  C_INFO  :=
  C_OK    :=
  C_WARN  :=
  C_ERR   :=
  C_RST   :=
endif

# --- Reglas -----------------------------------------------------------------
.PHONY: all deps run test clean distclean install uninstall help check-deps

all: check-deps $(TARGET)

# -------------------------------------------------- Verificación de sistema
check-deps:
	@command -v $(CC) >/dev/null 2>&1 || { \
	    printf "$(C_ERR)[ERROR]$(C_RST) gcc no encontrado\n"; exit 1; }
	@command -v $(PKG_CONFIG) >/dev/null 2>&1 || { \
	    printf "$(C_ERR)[ERROR]$(C_RST) pkg-config no encontrado\n"; exit 1; }
	@$(PKG_CONFIG) --exists sdl2     || { \
	    printf "$(C_ERR)[ERROR]$(C_RST) SDL2 no encontrado. Ejecuta scripts/setup.sh\n"; exit 1; }
	@$(PKG_CONFIG) --exists SDL2_ttf || { \
	    printf "$(C_ERR)[ERROR]$(C_RST) SDL2_ttf no encontrado. Ejecuta scripts/setup.sh\n"; exit 1; }
	@$(PKG_CONFIG) --exists gmp      || { \
	    printf "$(C_ERR)[ERROR]$(C_RST) GMP no encontrado. Ejecuta scripts/setup.sh\n"; exit 1; }

# -------------------------------------------------- Terceros (libbf / cJSON)
# Marca de "ya verificado" para no re-ejecutar git clone en cada compilación.
DEPS_STAMP   := $(BUILD_DIR)/.deps_checked

deps: $(DEPS_STAMP)

$(DEPS_STAMP):
	@mkdir -p $(dir $@)
	@NEED_LIBBF=0; \
	if [ ! -s $(LIBBF_DIR)/libbf.c ] || [ ! -s $(LIBBF_DIR)/cutils.c ]; then NEED_LIBBF=1; fi; \
	NEED_CJSON=0; \
	if [ ! -s $(CJSON_DIR)/cJSON.c ]; then NEED_CJSON=1; fi; \
	if [ $$NEED_LIBBF -eq 1 ] || [ $$NEED_CJSON -eq 1 ]; then \
	    if ! command -v git >/dev/null 2>&1; then \
	        printf "$(C_ERR)[ERROR]$(C_RST) git es necesario para descargar libbf/cJSON\n"; \
	        exit 1; \
	    fi; \
	fi; \
	if [ $$NEED_LIBBF -eq 1 ]; then \
	    printf "$(C_INFO)[FETCH]$(C_RST) libbf (git clone)\n"; \
	    rm -rf $(LIBBF_DIR); \
	    git clone --depth 1 https://github.com/Bellard/libbf.git $(LIBBF_DIR) \
	        >/dev/null 2>&1 || { \
	        printf "$(C_ERR)[ERROR]$(C_RST) No se pudo clonar libbf\n"; exit 1; }; \
	fi; \
	if [ $$NEED_CJSON -eq 1 ]; then \
	    printf "$(C_INFO)[FETCH]$(C_RST) cJSON (git clone)\n"; \
	    rm -rf $(CJSON_DIR); \
	    git clone --depth 1 https://github.com/DaveGamble/cJSON.git $(CJSON_DIR) \
	        >/dev/null 2>&1 || { \
	        printf "$(C_ERR)[ERROR]$(C_RST) No se pudo clonar cJSON\n"; exit 1; }; \
	fi; \
	touch $@

$(THIRD_OBJS): | $(DEPS_STAMP)

# -------------------------------------------------- Enlazado del binario
$(TARGET): $(ALL_OBJS)
	@mkdir -p $(dir $@)
	@if [ ! -s $(SRC_DIR)/main.c ]; then \
	    printf "$(C_WARN)[WARN]$(C_RST) $(SRC_DIR)/main.c está vacío; \
	    el enlazado fallará con \"undefined reference to main\"\n"; \
	fi
	@printf "$(C_INFO)[LD]$(C_RST)    $@\n"
	@$(CC) $(ALL_OBJS) $(LDFLAGS) $(LDLIBS) -o $@

# -------------------------------------------------- Compilación de objetos
# Objetos propios (src/**)
$(OBJ_DIR)/src/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(dir $@)
	@printf "$(C_INFO)[CC]$(C_RST)    $<\n"
	@$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# Objetos de libbf
$(OBJ_DIR)/$(THIRD_PARTY)/libbf/%.o: $(THIRD_PARTY)/libbf/%.c
	@mkdir -p $(dir $@)
	@printf "$(C_INFO)[CC]$(C_RST)    $< (third_party)\n"
	@$(CC) $(CFLAGS) -Wno-unused-function -Wno-sign-compare -c $< -o $@

# Objetos de cJSON
$(OBJ_DIR)/$(THIRD_PARTY)/cJSON/%.o: $(THIRD_PARTY)/cJSON/%.c
	@mkdir -p $(dir $@)
	@printf "$(C_INFO)[CC]$(C_RST)    $< (third_party)\n"
	@$(CC) $(CFLAGS) -Wno-unused-function -c $< -o $@

-include $(DEPS)

# -------------------------------------------------- Ejecución
run: $(TARGET)
	@cd $(CURDIR) && ./$(TARGET) $(ARGS)

# -------------------------------------------------- Tests
TEST_SRCS    := $(wildcard $(TEST_DIR)/test_*.c)
TEST_BINS    := $(patsubst $(TEST_DIR)/%.c,$(BIN_DIR)/%.test,$(TEST_SRCS))

# Objetos propios excluyendo main.o (para no duplicar main en los tests)
OBJS_NO_MAIN := $(filter-out $(OBJ_DIR)/src/main.o,$(OBJS))

$(BIN_DIR)/%.test: $(TEST_DIR)/%.c $(OBJS_NO_MAIN) $(THIRD_OBJS)
	@mkdir -p $(dir $@)
	@printf "$(C_INFO)[CC]$(C_RST)    $< (test)\n"
	@$(CC) $(CFLAGS) $< $(OBJS_NO_MAIN) $(THIRD_OBJS) \
	    $(LDFLAGS) $(LDLIBS) -o $@

test: check-deps $(TEST_BINS)
	@if [ -z "$(TEST_BINS)" ]; then \
	    printf "$(C_WARN)[WARN]$(C_RST) No hay tests en $(TEST_DIR)/\n"; exit 0; \
	fi
	@set -e; \
	for t in $(TEST_BINS); do \
	    printf "$(C_OK)[TEST]$(C_RST)  $$t\n"; \
	    $$t; \
	done
	@printf "$(C_OK)[OK]$(C_RST)    Todos los tests pasaron\n"

# -------------------------------------------------- Limpieza
clean:
	@printf "$(C_INFO)[RM]$(C_RST)    $(BUILD_DIR)\n"
	@rm -rf $(BUILD_DIR)

distclean: clean
	@printf "$(C_INFO)[RM]$(C_RST)    $(LIBBF_DIR) $(CJSON_DIR)\n"
	@rm -rf $(LIBBF_DIR) $(CJSON_DIR)

# -------------------------------------------------- Instalación
PREFIX       ?= /usr/local
BINDIR       ?= $(PREFIX)/bin
DATADIR      ?= $(PREFIX)/share/$(PROJECT)

install: $(TARGET)
	@install -d $(DESTDIR)$(BINDIR)
	@install -m 755 $(TARGET) $(DESTDIR)$(BINDIR)/$(PROJECT)
	@install -d $(DESTDIR)$(DATADIR)/fonts
	@if [ -f assets/fonts/DejaVuSans.ttf ]; then \
	    install -m 644 assets/fonts/DejaVuSans.ttf \
	        $(DESTDIR)$(DATADIR)/fonts/DejaVuSans.ttf; \
	fi
	@printf "$(C_OK)[OK]$(C_RST)    Instalado en $(DESTDIR)$(BINDIR)/$(PROJECT)\n"

uninstall:
	@rm -f  $(DESTDIR)$(BINDIR)/$(PROJECT)
	@rm -rf $(DESTDIR)$(DATADIR)
	@printf "$(C_OK)[OK]$(C_RST)    Desinstalado\n"

# -------------------------------------------------- Ayuda
help:
	@echo "Targets de $(PROJECT) v$(VERSION):"
	@echo ""
	@echo "  make                Compila en modo release → $(TARGET)"
	@echo "  make DEBUG=1        Compila en modo debug (-g -O0)"
	@echo "  make deps           Fuerza verificación/descarga de libbf y cJSON"
	@echo "  make run            Compila y ejecuta la GUI"
	@echo "  make run ARGS=x     Ejecuta pasando argumentos"
	@echo "  make test           Compila y ejecuta todos los tests"
	@echo "  make clean          Borra build/"
	@echo "  make distclean      Borra build/ y third_party/{libbf,cJSON}"
	@echo "  make install        Instala en \$$PREFIX (def. /usr/local)"
	@echo "  make uninstall      Desinstala"
	@echo "  make help           Muestra esta ayuda"
	@echo ""
	@echo "Variables útiles:"
	@echo "  DEBUG=1             Modo depuración"
	@echo "  PREFIX=/opt/foo     Prefijo de instalación"
	@echo "  ARGS='...'          Argumentos para 'make run'"
	@echo "  CC=clang            Compilador alternativo"
