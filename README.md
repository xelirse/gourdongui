# README.md

```markdown
# gourdongui

Interfaz gráfica en C + SDL2 para el **conteo exacto de números primos** π(x) mediante una implementación de los algoritmos combinatorios de Lehmer / Meissel-Lehmer, con soporte de aritmética de precisión arbitraria (GMP), checkpoints reanudables y persistencia de sesiones.

> **Estado**: proyecto experimental / en desarrollo activo.
> **Licencia**: dominio público (ver [Licencia](#licencia)).

---

## 📸 Captura

*(Añadir captura de la ventana aquí cuando esté disponible)*

---

## ✨ Características

- **Conteo exacto de π(x)** con una variante de **Lehmer (Meissel-Lehmer)** con caché de `φ(x, s)`, tabla precomputada y shortcuts clásicos (`p_s² > x`).
- **BigInt** vía GMP (`mpz_t`) para entradas de hasta **47 dígitos decimales**.
- **BigFloat** propio (mantisa de 64 bits) para raíces cúbicas y logaritmos.
- **Interfaz gráfica** con SDL2 + SDL2_ttf:
  - Campo de texto para `x` (solo dígitos, hasta 47).
  - Barra de progreso con **4 decimales**.
  - Estadísticas en vivo: fase actual, `φ_ops`, estimación y **`ln(x) − ln(φ_ops)`** a 5 decimales.
  - **Ciclo de predicción de 4 s**: muestrea `ln(x) − ln(φ)` en t = 1, 2, 3 s, ajusta una parábola y predice las fechas para `⌊v⌋`, `⌊v⌋−1`, `⌊v⌋−2` y `4`, mostrando también `ln(t_prev) − ln(t_cur)` entre fechas consecutivas.
- **Pausa / reanudación** cooperativa (Space) sin bloquear la UI.
- **Cancelación** limpia (L durante un cálculo → cancela y carga la sesión).
- **Sesiones persistentes en JSON**:
  - Guardado **atómico** (`.tmp` + `rename`).
  - Checkpoint del **bucle principal** de Lehmer (reanudable).
  - Checkpoint de la **pila de recursión** de `φ(x, a)` (reanudable, ~30 KB típicos).
  - **Backup horario** automático durante el cálculo activo.
- **Tiempo activo acumulado** (`HH:MM:SS`), que **no cuenta** mientras está pausado y se conserva al reanudar.
- **Icono de ventana** generado embebido (BMP 16×16) con la letra π en gradiente amarillo → cyan sobre fondo transparente.
- **Dependencias mínimas y vendorizadas**: `libbf` (BigFloat) y `cJSON` propios incluidos en `third_party/`.

---

## 🧠 Sobre el algoritmo

El proyecto implementa el núcleo combinatorio de **Meissel-Lehmer**:

$$
\pi(x) = \varphi(x, a) + \frac{(b+a-2)(b-a+1)}{2}
         - \sum_{i=a}^{b-1} \pi(x/p_i)
         - \sum_{i=a}^{c-1} \sum_{j=i}^{\pi(\sqrt{x/p_i})-1} \bigl(\pi(x/(p_i p_j)) - j\bigr)
$$

con

$$
a = \pi(x^{1/4}), \qquad b = \pi(\sqrt{x}), \qquad c = \pi(x^{1/3}).
$$

Incluye las optimizaciones habituales:

- Caché hash de `(x, s) → φ(x, s)` (2²³ entradas).
- Caché hash de `x → π(x)` (2²² entradas).
- Tabla precomputada de `φ` para `x < 10⁵`, `s < 30`.
- Shortcut `p_s² > x ⟹ φ(x, s) = π(x) − s + 1`.
- Shortcut `p_s² > x` dentro de `φ` (evita recursión profunda).

> **Nota honesta sobre el nombre**: el proyecto se llama `gourdongui` por el interés original en el algoritmo de Xavier Gourdon, pero la implementación actual es **Lehmer**, no Gourdon completo (Deleglise-Rivat). Gourdon requiere miles de líneas y aritmética de 128 bits; para el rango práctico de una GUI, Lehmer es suficientemente rápido y mucho más mantenible. El checkpoint de la pila de `φ` y el del bucle principal son la base para migrar a Gourdon en el futuro.

---

## ⚠️ Límites prácticos

El código usa `uint64_t` internamente, por lo que el cálculo exacto está limitado a **x < 2⁶⁴ ≈ 1.8 × 10¹⁹**. Además, el coste de Lehmer crece como `O(x^{2/3} / log² x)` y el tamiz necesita `√x` bytes:

| x | Comportamiento |
|---|---|
| `≤ 10¹¹` | Exacto, segundos. **Recomendado** para probar la reanudación. |
| `10¹² – 10¹⁴` | Exacto, minutos – horas. Avisos en stderr. |
| `10¹⁵ – 10¹⁶` | Exacto, horas – días. La caché de `φ` **thrashea** (10¹⁰ pares únicos vs 8 M entradas): el progreso se queda en ~15 % durante mucho tiempo. |
| `> 10¹⁶` | No viable en hardware doméstico. |
| `> 2⁶⁴` | Fallback automático a **aproximación R(x)** = `li(x) − ½·li(√x)` (~0.1 % de error, ~15 cifras significativas). |

Los avisos graduales se emiten por stderr en `10¹¹`, `10¹²`, `10¹⁴` y `10¹⁶`.

> **Para ver la reanudación funcionando en tiempos razonables, usar `x ≤ 10¹¹`**.

---

## 🛠️ Compilación

### Dependencias del sistema

- `gcc` (o `clang`) con C11.
- `make`, `pkg-config`.
- **SDL2** y **SDL2_ttf**.
- **GMP**.
- `git` (para clonar `libbf` y `cJSON` en la primera compilación).

Instalación por distribución:

```bash
# Debian / Ubuntu
sudo apt install build-essential pkg-config libsdl2-dev libsdl2-ttf-dev libgmp-dev git

# Fedora
sudo dnf install gcc make pkgconf-pkg-config SDL2-devel SDL2_ttf-devel gmp-devel git

# Arch
sudo pacman -S base-devel pkgconf sdl2 sdl2_ttf gmp git
```

O usa el script incluido:

```bash
./scripts/setup.sh
```

### Compilar

```bash
./scripts/build.sh          # release
./scripts/build.sh debug    # -g -O0
make DEBUG=1                # equivalente
```

El binario queda en `build/bin/primecount_gui`.

### Ejecutar

```bash
./scripts/run.sh
# o
./build/bin/primecount_gui [ruta/a/sesion.json]
```

Por defecto la sesión activa es `sessions/default.json`.

---

## 🎮 Controles

| Tecla | Acción |
|---|---|
| `Enter` | Iniciar cálculo (o reanudar si hay checkpoint válido para la `x` actual) |
| `Space` | Pausar / reanudar el cálculo en curso; si hay sesión cargada y no hay cálculo activo, arranca el cálculo |
| `S` | Guardar sesión (incluye checkpoints y tiempo acumulado) |
| `L` | Cargar sesión. Si hay un cálculo en curso, lo **cancela** y carga en el siguiente frame |
| `Backspace` | Borrar último dígito |
| `Delete` / `Ctrl+A` | Limpiar campo |
| `Ctrl+C` / `Ctrl+V` | Copiar / pegar (el pegado se filtra a dígitos) |
| Cerrar ventana | Guarda la sesión y sale ordenadamente |

---

## 🗂️ Estructura del proyecto

```
gourdongui/
├── Makefile
├── README.md
├── LICENSE
├── .gitignore
├── scripts/
│   ├── setup.sh          # instala dependencias del sistema
│   ├── build.sh          # wrapper de make
│   ├── run.sh            # ejecuta el binario
│   └── clean.sh          # limpia build/
├── src/
│   ├── main.c
│   ├── app.h / app.c     # ciclo de vida, timing, backup horario, helpers
│   ├── api.h / api.c     # API pública (pcgui_*): sesiones y π(x)
│   ├── icon_bmp.h        # icono π embebido (BMP 16x16)
│   ├── core/
│   │   ├── gourdon.h / gourdon.c        # Lehmer + checkpoints + R(x)
│   │   ├── sieve.h / sieve.c            # criba de primos
│   │   ├── phi.h / phi.c                # φ(x, s) (reservado)
│   │   ├── bigint_utils.h / .c          # wrapper GMP
│   │   └── bigfloat_utils.h / .c        # wrapper libbf
│   ├── ui/
│   │   ├── ui.h / ui.c                  # bucle de eventos y render
│   │   ├── input_field.h / .c           # campo de texto + resultado + status
│   │   ├── progress_bar.h / .c          # barra con 4 decimales
│   │   └── button.h / .c                # pie con atajos
│   ├── session/
│   │   ├── session.h / session.c        # persistencia JSON
│   │   └── checkpoint.h / .c            # (reservado)
│   └── util/
│       ├── logger.h / .c                # LOG_INFO / WARN / ERROR
│       └── timer.h / .c                 # timer monotónico
├── include/
│   └── primecount_gui.h                 # API pública (tipos y funciones)
├── tests/
│   ├── test_bigint.c
│   ├── test_bigfloat.c
│   └── test_session.c
├── third_party/
│   ├── libbf/                           # bigfloat propio
│   └── cJSON/                           # parser/serializador JSON propio
├── assets/
│   └── fonts/
│       └── DejaVuSans.ttf               # fuente para SDL_ttf
└── sessions/                            # (runtime) sesiones y backups
```

---

## 📄 Formato de sesión (JSON)

Ejemplo de una sesión guardada a mitad de `φ(x, a)`:

```json
{
    "x": "1234567890123456",
    "progress": 0.15,
    "phi_ops": "4186112",
    "log_x": 34.84756,
    "elapsed_sec": 37.42,
    "last_backup_sec": 0.0,
    "checkpoint": {
        "valid": 1,
        "x": "1234567890123456",
        "i": "15678",
        "sum": "9876543210",
        "phi_ops": "4186112"
    },
    "phi_checkpoint": {
        "valid": 1,
        "x_top": "1234567890123456",
        "a_top": 1229,
        "depth": 487,
        "reg": "1234567890123",
        "phi_ops": "4186112",
        "frames": [
            [ "1234567890123456", 1229, 1, "0" ],
            [ "1234567890123456", 1228, 0, "0" ]
        ]
    }
}
```

- **`checkpoint`**: checkpoint del bucle principal (más reciente). Si está presente, tiene prioridad sobre `phi_checkpoint` al reanudar.
- **`phi_checkpoint`**: pila de recursión de `φ(x, a)` serializada. Tamaño típico: **~30 KB** para `x ≈ 10¹⁶`, **~2.5 KB** para `x ≈ 10¹¹`.
- **`elapsed_sec`**: tiempo activo acumulado (pausa no cuenta). Se restaura al cargar.
- **`last_backup_sec`**: `elapsed_sec` en el último backup horario.

### Backups horarios

Cada **3600 s de cálculo activo**:

1. Se guarda una copia en `<session_file>.<YYYYMMDD-HHMMSS>.bak`.
2. Se borra `<session_file>` del disco (en memoria no se toca nada).
3. Se reescribe `<session_file>` con el estado actual.

Si el guardado del backup falla, el archivo original **no** se borra.

---

## 🧪 Tests

```bash
make test
```

Compila y ejecuta:

- `test_bigint`: parseo/formateo GMP, roundtrips de 47 dígitos, aritmética.
- `test_bigfloat`: capa de memoria de `cutils`, byte-order, `align_up`, `cbrt`.
- `test_session`: API pública de sesiones (crear, guardar, cargar, validar, JSON inválido).

---

## 📦 Instalación

```bash
sudo make install          # /usr/local/bin/primecount_gui
sudo make install PREFIX=/opt/gourdongui
sudo make uninstall
```

Instala el binario y la fuente `DejaVuSans.ttf` en `$PREFIX/share/gourdongui/fonts/`.

---

## 🧩 Limitaciones conocidas

- **El nombre es aspiracional**: la implementación actual es Lehmer, no Gourdon completo. Ver [Sobre el algoritmo](#sobre-el-algoritmo).
- **Rendimiento en `x ≥ 10¹⁵`**: la caché de `φ` thrashea; el progreso se queda en ~15 % durante mucho tiempo. El checkpoint permite guardar/reanudar el estado atascado, pero no acelera el cálculo.
- **`uint64_t` interno**: `x > 2⁶⁴` cae a aproximación `R(x)` (no exacta).
- **Checkpoints de `φ`**: no se serializan las cachés (`phi_cache`, `lehmer_cache`). Al reanudar, se reconstruyen bajo demanda; el coste de reconstrucción es parte del trabajo restante.
- **Un solo cálculo a la vez**: el hilo de cálculo es único; no hay paralelismo multinúcleo.
- **Sin `Escape`**: la cancelación se hace con `L` (que cancela y carga) o cerrando la ventana. `Space` pausa, no cancela.
- **Fuente**: `assets/fonts/DejaVuSans.ttf` debe existir; si falta, la app arranca pero no dibuja texto.

---

## 🗺️ Roadmap

- [ ] Implementar Gourdon completo (Deleglise-Rivat) con GMP y aritmética de 128 bits.
- [ ] Paralelizar el bucle principal (pthreads / OpenMP).
- [ ] Serializar las cachés de `φ` y `π` en el checkpoint (opcional, binario).
- [ ] Detección automática de thrashing y sugerencia de `x` máximo.
- [ ] Modo CLI sin SDL2 (solo `pcgui_pi_str`).
- [ ] Exportar resultado y estadísticas a CSV/JSON.
- [ ] Empaquetado `.desktop` (Linux), `.ico` (Windows) y `.app` (macOS).

---

## 🤝 Contribuir

Las contribuciones son bienvenidas. Por favor:

1. Abre un *issue* describiendo el problema o la mejora.
2. Si es código, envía un *pull request* con:
   - Compilación limpia con `make DEBUG=1` (`-Wall -Wextra -Wpedantic`).
   - Tests pasando (`make test`).
   - Si toca el algoritmo, indica el rango de `x` probado y el resultado esperado.

---

## 📜 Licencia

Este proyecto se distribuye en **dominio público** mediante la [Unlicense](https://unlicense.org/).

```
This is free and unencumbered software released into the public domain.

Anyone is free to copy, modify, publish, use, compile, sell, or distribute
this software, either in source code form or as a compiled binary, for any
purpose, commercial or non-commercial, and by any means.

In jurisdictions that recognize copyright laws, the author or authors of
this software dedicate any and all copyright interest in the software to
the public domain. We make this dedication for the benefit of the public
at large and to the detriment of our heirs and successors. We intend this
dedication to be an overt act of relinquishment in perpetuity of all
present and future rights to this software under copyright law.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

For more information, please refer to <https://unlicense.org/>
```

También puedes usar el texto de **CC0 1.0 Universal** si lo prefieres; ambos son equivalentes para liberar al dominio público.

---

## 🙏 Créditos

- **Xavier Gourdon** por su artículo *"Computation of the number of primes"* (2001) y por el algoritmo que da nombre al proyecto.
- **Kim Walisch** por [`primecount`](https://github.com/kimwalisch/primecount), la implementación de referencia de Gourdon/Deleglise-Rivat.
- **Fabrice Bellard** por [`libbf`](https://bellard.org/libbf/), cuya API adaptamos en `third_party/libbf/`.
- **Dave Gamble** por [`cJSON`](https://github.com/DaveGamble/cJSON), cuya API adaptamos en `third_party/cJSON/`.
- **Tomás Oliveira e Silva**, **Thomas R. Nicely** y la comunidad de `primesieve` por los valores de referencia de π(x).
- **DejaVu Fonts** por la fuente `DejaVuSans.ttf`.

---

## 🔗 Enlaces

- Repositorio: <https://github.com/xelirse/gourdongui>
- Issues: <https://github.com/xelirse/gourdongui/issues>
- Referencia de π(x) (OEIS): [A000720](https://oeis.org/A000720)
- Valores de π(10ⁿ) (OEIS): [A006880](https://oeis.org/A006880)
- `primecount`: <https://github.com/kimwalisch/primecount>

---

## 🇬🇧 English summary

**gourdongui** is a C + SDL2 GUI for exact prime counting π(x) using a Lehmer/Meissel-Lehmer implementation with:

- GMP-backed big integers (up to 47 decimal digits).
- Custom bigfloat (64-bit mantissa) and JSON parser (`third_party/`).
- Live progress bar (4 decimals), phase indicator, `φ_ops` counter, and `ln(x) − ln(φ_ops)` diagnostic.
- 4-second prediction cycle: samples the diagnostic at t = 1, 2, 3 s, fits a parabola, and predicts timestamps for `⌊v⌋`, `⌊v⌋−1`, `⌊v⌋−2`, and `4`.
- Pause/resume (Space), cancel-and-load (L), save (S), start/resume (Enter).
- Resumable JSON sessions with **loop checkpoint** (main Lehmer loop) and **phi checkpoint** (explicit recursion stack for `φ(x, a)`, ~30 KB typical).
- Hourly automatic backups during active computation.
- Accumulated active time (paused time does not count), persisted in the session.

**Practical limits**: exact up to `x < 2⁶⁴`; comfortable up to `x ≈ 10¹¹` (seconds); `10¹⁵–10¹⁶` thrashes the `φ` cache and is not practical. Above `2⁶⁴`, falls back to the Riemann `R(x)` approximation (~0.1 % error).

**License**: public domain (Unlicense).
```

---

## 🔍 Notas sobre el README

- **Idioma**: español como principal (coherente con tu desarrollo y el nombre del repo), con un **resumen en inglés** al final para visitantes internacionales.
- **Honestidad sobre el algoritmo**: el README dice explícitamente que la implementación actual es **Lehmer**, no Gourdon completo. Es importante para no decepcionar a quien llegue buscando el algoritmo de Xavier Gourdon.
- **Secciones que quizá quieras rellenar**:
  - La **captura** (`📸 Captura`): añade una imagen real de la GUI.
  - Los **enlaces** de issues: ya apuntan a tu repo.
  - Si añades un `LICENSE` file, el bloque de la Unlicense ya está listo para copiar.
- **Si prefieres el README en inglés**: dímelo y te lo reescribo completo. También puedo adaptarlo para que sea más corto (versión "minimal") o para que incluya badges de GitHub Actions si montas CI.
