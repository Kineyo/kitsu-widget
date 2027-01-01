# Guia de Contribucion (CONTRIBUTING)

Gracias por tu interés en contribuir a **Kitsu v4**. Este documento describe las directrices de diseño, dependencias, estándares de código y flujo de pruebas para el workspace **Blood v0.0.29**.

---

## 1. Reglas Arquitectonicas Innegociables

Antes de enviar código o abrir un Pull Request, respeta estos pilares fundamentales:

1. **Límite de CPU (`max 3 núcleos` + `nice -n 15`) e Higiene de Memoria:**
   - Todo arranque local de `llama-server` debe limitar hilos (`-t` y `-tb`) a un máximo de **3 núcleos** y ejecutarse con prioridad **`nice -n 15`** (`setpriority(PRIO_PROCESS, 0, 15)`).
   - En Linux, configura `PR_SET_PDEATHSIG` (`SIGTERM`) en procesos hijos para evitar daemons huérfanos.
2. **Política de Cero Emojis:**
   - La interfaz gráfica, los diálogos, las notificaciones, los logs y la documentación **no utilizan emojis Unicode**.
   - Representa estados e iconos con geometría vectorial y etiquetas tipográficas limpias.
3. **Política de Cero "Pensando..." (No-Thinking):**
   - No muestres textos `"Pensando..."`, puntos flotantes ni estados visuales de espera al consultar la IA.
   - `llama-server` debe lanzarse con `--reasoning off --reasoning-budget 0` para que `LiquidAI/LFM3-1.7B` responda directamente en `message.content`.
4. **Altura Coherente y 20 Estados Flow:**
   - Todos los sprites en `assets/states/` deben respetar el lienzo `512x512` con línea de piso `y_floor = 476` (poses sentadas `328px`, poses de pie `420px`).
5. **Bucles de Eventos Sin Bloqueos y Seguridad:**
   - Nunca bloquees el bucle Wayland/GTK3 con red, D-Bus síncrono o inferencia.
   - Guarda llaves Cloud exclusivamente en `~/.config/kitsu/secrets.json` con permisos `0600`.
   - Prohibido usar `bash -c` con interpolación de cadenas; usa argumentos vectorizados.

---

## 2. Preparacion del Entorno de Desarrollo

### Dependencias del Sistema

```bash
# Ubuntu / Debian / Pop!_OS:
sudo apt-get update && sudo apt-get install -y \
    clang lld make pkg-config curl tar git \
    libwayland-bin libwayland-dev wayland-protocols \
    libgtk-3-dev libgtk-layer-shell-dev libsystemd-dev \
    libcurl4-openssl-dev zlib1g-dev

# Arch Linux / Manjaro:
sudo pacman -Syu --needed \
    clang lld make pkgconf curl git \
    wayland wayland-protocols gtk3 gtk-layer-shell systemd-libs zlib
```

Asegúrate de tener **Blood v0.0.29** en `~/.blood/bin` y en tu `PATH`:
```bash
export PATH="$HOME/.blood/bin:$PATH"
blood --version
```

### Compilación y Pruebas Locales

```bash
# 1. Verificación estática y pruebas unitarias Blood
blood check
blood test

# 2. Compilación completa (binario Blood + shims C FFI)
make all

# 3. Verificación de sprites y línea base coherente
./bin/kitsu sprites-process --verify assets/states

# 4. Sintaxis de scripts shell
bash -n run.sh install.sh bin/kitsu-power bin/kitsu-avatar scripts/*.sh

# 5. Verificación de invariantes
grep -rn -i 'pensando' pkg/ app/ src/ lib/ lua/
```

---

## 3. Estandares de Codigo

### Blood (`pkg/kitsu_*/*.blood`, `app/kitsu/*.blood`)
- Mantén paquetes pequeños, cohesivos y con fronteras FFI explícitas.
- Sigue el formato definido en `.editorconfig` (4 espacios, LF, UTF-8).
- Documenta funciones públicas y contratos FFI con comentarios concisos.

### C FFI Shims (`src/*.c`, `src/*.h`)
- Compila limpio con `clang` (`-Wall -Wextra -Werror=implicit-function-declaration`).
- Valida punteros Wayland, GTK3 y `sd-bus`, y libera memoria temporal sin fugas.

### Recursos Visuales (`assets/states/`)
- Mantén fondo 100% transparente (RGBA), sin metadatos EXIF y con altura coherente sobre `y_floor = 476`.
- Valida cada cambio con `./bin/kitsu sprites-process --verify assets/states`.

---

## 4. Guia de Commits y Pull Requests

Seguimos [Conventional Commits](https://www.conventionalcommits.org/) (`feat:`, `fix:`, `refactor:`, `perf:`, `docs:`, `chore:`).

Antes de abrir un PR:
1. Ejecuta `blood check`, `blood test` y `make all`.
2. Ejecuta `bash -n` sobre cualquier script modificado.
3. Confirma cero emojis en código/documentación y cero cadenas `"Pensando..."`.
4. Confirma el límite de 3 núcleos y `nice -n 15` en `llama-server`.
5. Verifica `./bin/kitsu sprites-process --verify assets/states` si tocaste sprites o renderizado.
