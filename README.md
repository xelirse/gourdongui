# gourdongui

Interfaz gráfica en C + SDL2 para el **conteo exacto de números primos** $\pi(x)$ mediante una implementación de los algoritmos combinatorios de Lehmer / Meissel-Lehmer, con soporte de aritmética de precisión arbitraria (GMP), checkpoints reanudables y persistencia de sesiones.

> **Estado**: proyecto experimental / en desarrollo activo.
> **Licencia**: dominio público (ver [Licencia](#-licencia)).

---

## 📸 Captura

![Ventana de gourdongui](screenshots/2026-12-28_23-44.png)  
![Ventana de gourdongui](screenshots/2026-12-28_23-44_1.png)

---

## ✨ Características

- **Conteo exacto de $\pi(x)$** con una variante de **Lehmer (Meissel-Lehmer)** con caché de $\varphi(x, s)$, tabla precomputada y shortcuts clásicos ($p_s^2 > x$).
- **BigInt** vía GMP (`mpz_t`) para entradas de hasta **47 dígitos decimales**.
- **BigFloat** propio (mantisa de 64 bits) para raíces cúbicas y logaritmos.
- **Interfaz gráfica** con SDL2 + SDL2_ttf:
  - Campo de texto para `x` (solo dígitos, hasta 47), con cursor editable mediante flechas izquierda/derecha, Inicio/Fin y clic izquierdo. Inserción y borrado en la posición del cursor.
  - Barra de progreso con **4 decimales**.
  - Estadísticas en vivo: fase actual, `φ_ops`, estimación y **`ln(x) − ln(φ_ops)`** a 7 decimales.
  - **Ciclo de predicción de 4 s**:
    - Muestrea $\ln(x) - \ln(\varphi)$ al cruzar $t = 1, 2$ y $3$ s.
    - Al inicio del segundo 4 (3ª muestra) ajusta una **parábola** por diferencias divididas y predice las fechas para $\lfloor v \rfloor$, $\lfloor v \rfloor - 1$, $\lfloor v \rfloor - 2$ y $4$.
    - Mantiene **4 arrays circulares de tamaño 15** (solo en memoria, no se serializan): `T0 − now`, `T1 − T0`, `T2 − T1`, `T3 − T2`. La predicción final ancla en `T0` (dinámico) y suma el **promedio de los últimos 15** de cada array para `T1`, `T2`, `T3`. Con menos de 3 muestras cae a polinomio puro.
    - Las fechas solo se actualizan **al inicio del segundo 4** de cada ciclo; el resto del tiempo permanecen congeladas.
    - Cada fila muestra `T=<target>  <YYYY-MM-DD HH:MM:SS>  Faltan X A Y M Z D HH:MM:SS` (countdown vivo desde el instante actual).
- **Pausa / reanudación** cooperativa (Space) sin bloquear la UI.
- **Cancelación** limpia (L durante un cálculo → cancela y carga la sesión).
- **Sesiones persistentes en JSON**:
  - Guardado **atómico** (`.tmp` + `rename`) con **creación automática del directorio padre** (`ensure_parent_dir`).
  - Gestión de archivos de sesión (`session_list_dir` ordenado por `mtime` descendente y `session_delete_file`).
  - **Sesiones independientes por cálculo nuevo**, con nombres `session-YYYYMMDD-HHMMSS-NNNN.json`. La reserva exclusiva del nombre evita sobrescribir otra sesión incluso cuando se crean varias en el mismo segundo.
  - **Guardado automático al finalizar**: los campos `completed` y `result` se escriben cuando existe un resultado asociado a la `x` activa. Al cargar una sesión completada, se restaura el resultado.
  - **Reanudación de sesiones**: si hay un checkpoint válido para la misma `x`, el cálculo continúa usando el archivo de sesión existente.
  - Checkpoint del **bucle principal** de Lehmer (reanudable), incluyendo el `progress` exacto al momento del checkpoint (acotado a $[0.0, 1.0]$).
  - Checkpoint de la **pila de recursión** de $\varphi(x, a)$ (reanudable, ~30 KB típicos).
  - **Backup horario** automático durante el cálculo activo.
  - Al cargar, el progreso restaurado se muestra de inmediato (sin saltos a 0 % ni a 100 %); si el checkpoint del bucle es más reciente que el de $\varphi$, tiene prioridad.
- **Tiempo activo acumulado** (`HH:MM:SS`), que **no cuenta** mientras está pausado y se conserva al reanudar. Se muestra en la línea de estado y bajo el resultado.
- **Icono de ventana** generado embebido (BMP 16×16) con la letra $\pi$ en gradiente amarillo → cyan sobre fondo transparente.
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

- Caché hash de $(x, s) \to \varphi(x, s)$ ($2^{23}$ entradas).
- Caché hash de $x \to \pi(x)$ ($2^{22}$ entradas).
- Tabla precomputada de $\varphi$ para $x < 10^5$, $s < 30$.
- Shortcut $p_s^2 > x \implies \varphi(x, s) = \pi(x) - s + 1$.
- Shortcut $p_s^2 > x$ dentro de $\varphi$ (evita recursión profunda).

> **Nota honesta sobre el nombre**: el proyecto se llama `gourdongui` por el interés original en el algoritmo de Xavier Gourdon, pero la implementación actual es **Lehmer**, no Gourdon completo (Deleglise-Rivat). Gourdon requiere miles de líneas y aritmética de 128 bits; para el rango práctico de una GUI, Lehmer es suficientemente rápido y mucho más mantenible. El checkpoint de la pila de $\varphi$ y el del bucle principal son la base para migrar a Gourdon en el futuro.

---

## ⚠️ Límites prácticos

El código usa `uint64_t` internamente, por lo que el cálculo exacto está limitado a **$x < 2^{64} \approx 1.8 \times 10^{19}$**. Además, el coste de Lehmer crece como $O(x^{2/3} / \log^2 x)$ y el tamiz necesita $\sqrt{x}$ bytes:

| x | Comportamiento |
|---|---|
| `≤ 10¹¹` | Exacto, segundos. **Recomendado** para probar la reanudación. |
| `10¹² – 10¹⁴` | Exacto, minutos – horas. Avisos en stderr. |
| `10¹⁵ – 10¹⁶` | Exacto, horas – días. La caché de $\varphi$ **thrashea** ($10^{10}$ pares únicos vs 8 M entradas): el progreso se queda en ~15 % durante mucho tiempo. |
| `> 10¹⁶` | No viable en hardware doméstico. |
| `> 2⁶⁴` | Fallback automático a **aproximación $R(x)$** = $\mathrm{li}(x) - \frac{1}{2}\mathrm{li}(\sqrt{x})$ (~0.1 % de error, ~15 cifras significativas). |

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
| `←` / `→` | Mover el cursor un dígito a izquierda/derecha |
| Clic izquierdo en el campo | Colocar el cursor en la posición más cercana |
| `Inicio` / `Fin` | Mover el cursor al principio/final del número |
| `Backspace` | Borrar el dígito anterior al cursor |
| `Delete` | Borrar el dígito siguiente al cursor |
| `Ctrl+A` | Vaciar el campo (no selecciona texto) |
| `Ctrl+C` / `Ctrl+V` | Copiar el número completo / insertar solo dígitos en la posición del cursor |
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
│   ├── app.h / app.c     # ciclo de vida, timing, backup horario, reset de sesión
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
│   │   ├── session.h / session.c        # persistencia JSON, listado y borrado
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

### Sesión completada

Cuando un cálculo finaliza y la aplicación dispone de un resultado, la sesión puede guardar estos campos adicionales:

```json
{
  "x": "5",
  "progress": 1,
  "completed": true,
  "result": "3",
  "phi_ops": "0",
  "elapsed_sec": 0.0
}
```

El ejemplo es ilustrativo: los contadores y tiempos reales dependen de la ejecución. El resultado se almacena como **cadena decimal**, sin convertirlo a `double`.

- `completed: true` junto con `result` indica que existe un resultado guardado. Un `progress: 1` por sí solo **no** demuestra que el resultado esté disponible ni que sea exacto.
- Las sesiones antiguas sin `result` se pueden seguir cargando, pero el valor de π(x) no se puede reconstruir únicamente con `phi_ops`, `log_x` y el tiempo transcurrido.
- **Precisión**: el núcleo actual usa Lehmer exacto cuando `x` cabe en `uint64_t` y se puede completar el cálculo; para valores mayores, utiliza una aproximación. El indicador `completed` confirma que se guardó una salida, **no certifica exactitud matemática**.
- La creación de una sesión nueva no debe reemplazar los JSON anteriores. Al reanudar desde un checkpoint se mantiene el archivo de la sesión cargada.

### Sesión en curso

Ejemplo de una sesión guardada a mitad de $\varphi(x, a)$:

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
        "phi_ops": "4186112",
        "progress": 0.593338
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

- **`checkpoint`**: checkpoint del bucle principal (más reciente). Si está presente, tiene prioridad sobre `phi_checkpoint` al reanudar. Incluye **`progress`** (fracción $0.20 + 0.80 \cdot (i-a)/(b-a)$ al momento del checkpoint), que se restaura tal cual al cargar. Si una sesión antigua no tiene este campo y el `progress` de nivel superior es `1.0` (bug de versiones previas), se estima con el PNT para no mostrar 100 % durante el setup.
- **`phi_checkpoint`**: pila de recursión de $\varphi(x, a)$ serializada. Tamaño típico: **~30 KB** para $x \approx 10^{16}$, **~2.5 KB** para $x \approx 10^{11}$. Incluye `phi_ops` para restaurar el display $\ln(x) - \ln(\varphi_{\text{ops}})$.
- **`elapsed_sec`**: tiempo activo acumulado (pausa no cuenta). Se restaura al cargar.
- **`last_backup_sec`**: `elapsed_sec` en el último backup horario.
- Los **arrays de promediado** de la predicción viven solo en memoria (`static` en `input_field.c`) y no se serializan.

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
- **Rendimiento en `x ≥ 10¹⁵`**: la caché de $\varphi$ thrashea; el progreso se queda en ~15 % durante mucho tiempo. El checkpoint permite guardar/reanudar el estado atascado, pero no acelera el cálculo.
- **`uint64_t` interno**: $x > 2^{64}$ cae a aproximación $R(x)$ (no exacta).
- **Checkpoints de $\varphi$**: no se serializan las cachés (`phi_cache`, `lehmer_cache`). Al reanudar, se reconstruyen bajo demanda; el coste de reconstrucción es parte del trabajo restante.
- **Un solo cálculo a la vez**: el hilo de cálculo es único; no hay paralelismo multinúcleo.
- **Sin `Escape`**: la cancelación se hace con `L` (que cancela y carga) o cerrando la ventana. `Space` pausa, no cancela.
- **Fuente**: `assets/fonts/DejaVuSans.ttf` debe existir; si falta, la app arranca pero no dibuja texto.
- **Predicción y pausa**: si se pausa a mitad de un ciclo, el countdown `Faltan ...` sigue avanzando con wall time mientras `φ_ops` no; los tiempos se corrigen en el siguiente `compute_and_freeze`.
- **Arrays de promediado**: no persistentes. Al reiniciar el proceso o editar `x`, se reinician vacíos.
- **Guardado manual y cierre tras editar `x`**: si se modifica el número de una sesión cargada sin iniciar un cálculo nuevo, conviene guardar una copia antes de cerrar. La protección de nombres únicos se aplica al inicio de cálculos nuevos.
- **Indicador de scroll en Sesiones**: el ajuste visual para separarlo del botón Refrescar está identificado, pero debe incorporarse en `src/ui/sessions_tab.c` y verificarse visualmente.

---

## 🗺️ Roadmap

- [ ] Implementar Gourdon completo (Deleglise-Rivat) con GMP y aritmética de 128 bits.
- [ ] Paralelizar el bucle principal (pthreads / OpenMP).
- [ ] Serializar las cachés de $\varphi$ y $\pi$ en el checkpoint (opcional, binario).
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

Este proyecto se distribuye en **dominio público**.

```
Esto es software libre, liberado al dominio público.

Cualquier persona puede copiar, modificar, publicar, usar, compilar, vender
y distribuir este software, ya sea en forma de código fuente o como binario
compilado, con cualquier propósito y por cualquier medio.

El autor realiza esta dedicación en beneficio de toda la comunidad, como
un manifiesto abierto a perpetuidad. El deseo es que este proyecto sea un
punto de conexión para aprender, crear y compartir libremente, hoy y en el
futuro.

Más allá de fronteras y límites administrativos, este aporte se ofrece en
favor de todos, impulsando a futuras generaciones y a quienes continúan el
camino. Representa una entrega plena y generosa, sostenida por un respaldo
cercano, un cuidado constructivo y un vínculo voluntario que florece en la
cordialidad y el encuentro.

Cada línea de código se abre como un espacio de diálogo donde personas de
distintos lugares pueden explorar, perfeccionar y sumar ideas con naturalidad.
El trabajo compartido fortalece la creatividad colectiva y transforma la
curiosidad en herramientas útiles para quienes construyen hoy y mañana.

Así, el conocimiento circula con fluidez, celebrando la autonomía de cada
creador y la alegría de ver crecer una obra común. Es una invitación
permanente a colaborar con respeto, a experimentar sin temores y a dejar una
huella luminosa en el ecosistema abierto.
```

También puedes usar el texto de **CC0 1.0 Universal** si lo prefieres; ambos son equivalentes para liberar al dominio público.

---

## 🙏 Créditos

- **Xavier Gourdon** por su artículo *"Computation of the number of primes"* (2001) y por el algoritmo que da nombre al proyecto.
- **Kim Walisch** por [`primecount`](https://github.com/kimwalisch/primecount), la implementación de referencia de Gourdon/Deleglise-Rivat.
- **Fabrice Bellard** por [`libbf`](https://bellard.org/libbf/), cuya API adaptamos en `third_party/libbf/`.
- **Dave Gamble** por [`cJSON`](https://github.com/DaveGamble/cJSON), cuya API adaptamos en `third_party/cJSON/`.
- **Tomás Oliveira e Silva**, **Thomas R. Nicely** y la comunidad de `primesieve` por los valores de referencia de $\pi(x)$.
- **DejaVu Fonts** por la fuente `DejaVuSans.ttf`.

---

## 🔗 Enlaces

- Repositorio: <https://github.com/xelirse/gourdongui>
- Issues: <https://github.com/xelirse/gourdongui/issues>
- Referencia de $\pi(x)$ (OEIS): [A000720](https://oeis.org/A000720)
- Valores de $\pi(10^n)$ (OEIS): [A006880](https://oeis.org/A006880)
- `primecount`: <https://github.com/kimwalisch/primecount>

---

## 🇬🇧 English summary

**gourdongui** is a C + SDL2 GUI for exact prime counting $\pi(x)$ using a Lehmer/Meissel-Lehmer implementation with:

- GMP-backed big integers (up to 47 decimal digits).
- Custom bigfloat (64-bit mantissa) and JSON parser (`third_party/`).
- Live progress bar (4 decimals), phase indicator, `φ_ops` counter, and `ln(x) − ln(φ_ops)` diagnostic (7 decimals).
- 4-second prediction cycle:
  - Samples $\ln(x) - \ln(\varphi)$ at $t = 1, 2, 3$ s.
  - At the start of second 4, fits a parabola via divided differences and predicts timestamps for $\lfloor v \rfloor$, $\lfloor v \rfloor - 1$, $\lfloor v \rfloor - 2$, and $4$.
  - Maintains 4 in-memory circular arrays of size 15 (`T0−now`, `T1−T0`, `T2−T1`, `T3−T2`); the final prediction anchors at `T0` and adds the average of the last 15 values of each array for `T1..T3`. Falls back to pure polynomial when fewer than 3 samples exist.
  - Dates freeze until the start of the next second 4.
  - Each row displays `T=<target>  <YYYY-MM-DD HH:MM:SS>  Faltan X A Y M Z D HH:MM:SS` (live countdown).
- Pause/resume (Space), cancel-and-load (L), save (S), start/resume (Enter or Space when resumable).
- Resumable JSON sessions with automatic parent directory creation, session directory listing/deletion helpers (`session_list_dir`, `session_delete_file`), timestamped new sessions (`session-YYYYMMDD-HHMMSS.json`), **loop checkpoint** (main Lehmer loop, includes clamped `progress`), and **phi checkpoint** (explicit recursion stack for $\varphi(x, a)$, ~30 KB typical, includes `phi_ops`).
- Hourly automatic backups during active computation.
- Accumulated active time (paused time does not count), persisted in the session.
- Window icon: embedded 16×16 BMP with $\pi$ in yellow→cyan gradient on transparent background.

**Practical limits**: exact for x < 2⁶⁴ when the calculation completes; generally comfortable up to x ≈ 10¹¹ (seconds). From 10¹⁵ to 10¹⁶, the φ cache may thrash, making calculations impractical. For x ≥ 2⁶⁴, the current implementation falls back to an approximate R(x) value rather than an exact prime count.

**License**: public domain (Unlicense).
