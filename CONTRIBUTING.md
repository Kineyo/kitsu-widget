# Guía de Contribución (CONTRIBUTING)

Gracias por tu interés en contribuir a **Kitsu**. Este documento describe las directrices de diseño, dependencias, estándares de código y flujo de pruebas del proyecto.

---

## 1. Filosofía del Proyecto y Reglas Innegociables

Antes de enviar código o abrir un Pull Request, respeta estos pilares fundamentales:

1. **Límite de CPU (`max 3 núcleos` + `nice -n 15`) y Higiene de Memoria:**
   - Todo arranque local de `llama-server` debe limitar hilos (`-t` y `-tb`) a un máximo de **3 núcleos** y ejecutarse con prioridad **`nice -n 15`** (`setpriority(PRIO_PROCESS, 0, 15)`).
   - El motor nativo C11 debe liberar buffers temporales, evitar fugas en `png_loader.c` / `wayland_ui.c` y gestionar la salida limpia de `llama-server` (`PR_SET_PDEATHSIG`).
   - En la suite Lua/GTK3, balancea `cr:save()` / `cr:restore()` en Cairo y ejecuta recolección incremental (`collectgarbage("step", 100)`).
2. **Política de Cero Emojis:**
   - La interfaz gráfica, los diálogos, las notificaciones, los logs y la documentación **no utilizan emojis Unicode**.
   - Representa estados e iconos con geometría vectorial Cairo (`lib/icons.lua`, `assets/icons/`) y etiquetas tipográficas limpias.
3. **Política de Cero "Pensando..." (No-Thinking):**
   - No muestres textos `"Pensando..."`, puntos flotantes ni estados visuales de espera al consultar la IA.
   - `llama-server` debe lanzarse con `--reasoning off --reasoning-budget 0` para que `LiquidAI/LFM3-1.7B` responda directamente en `message.content`.
4. **Bucles de Eventos Sin Bloqueos:**
   - El bucle principal `poll()` (`src/main.c`) y el bucle `Gtk.main()` (`lib/main.lua`) nunca deben bloquearse con red, D-Bus síncrono ni disco lento. Usa hilos trabajadores + `eventfd` en C11 y `Gio.Subprocess` / `GLib.timeout_add` en Lua.
5. **Seguridad y Privacidad:**
   - Nunca incluyas claves de API ni rutas absolutas personales en el código fuente. Las credenciales Cloud se guardan en `~/.config/kitsu/secrets.json` con permisos `0600`.
   - Evita `bash -c` con interpolación de cadenas; usa argumentos vectorizados.

---

## 2. Preparación del Entorno de Desarrollo

### Dependencias del Sistema

#### Motor Wayland Nativo C11 (`bin/kitsu-widget` y `lib/kitsu_layer_shell.so`)
```bash
# Debian / Ubuntu / Pop!_OS:
sudo apt-get update && sudo apt-get install -y \
    build-essential gcc make curl git \
    libwayland-dev libwayland-bin libcurl4-gnutls-dev libsystemd-dev zlib1g-dev
```
*(Si `pkg-config` no está instalado pero existe un sysroot local en `build/sysroot/`, el `Makefile` lo detecta automáticamente.)*

#### Suite Híbrida Lua 5.3 + GTK3 + Módulos C++17 (`CMakeLists.txt`)
```bash
# Debian / Ubuntu / Pop!_OS:
sudo apt-get install -y \
    cmake pkg-config g++ \
    libglib2.0-dev libx11-dev libxfixes-dev libxi-dev \
    lua5.3 liblua5.3-dev lua-lgi \
    gir1.2-gtk-3.0 gir1.2-gdkpixbuf-2.0 gir1.2-pango-1.0 \
    python3 python3-pil

# Arch Linux / Manjaro:
sudo pacman -Syu --needed \
    base-devel cmake gcc pkgconf \
    lua53 lua53-lgi gtk3 glib2 \
    libx11 libxfixes libxi wayland curl systemd python-pillow
```

### Compilación Local

```bash
# 1. Compilar motor nativo Wayland C11 y módulo lib/kitsu_layer_shell.so
make all

# 2. (Opcional) Compilar extensiones C++17 / C99 de la suite GTK3
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j3
```

### Pruebas y Verificación

```bash
# Sintaxis de todos los scripts Lua (usando luac de Lua 5.3)
luac5.3 -p lua/brain.lua lib/*.lua lib/skills/*.lua
# o con el binario compilado por Makefile:
build/lua/lua-5.3.6/src/luac -p lua/brain.lua lib/*.lua lib/skills/*.lua

# Sintaxis de scripts Bash
bash -n run.sh install.sh bin/kitsu bin/kitsu-power bin/kitsu-avatar scripts/start_llama_liquid.sh

# Verificar librerías dinámicas
ldd bin/kitsu-widget lib/kitsu_layer_shell.so

# Verificar que no existan regresiones de "Pensando..."
grep -rn -i 'pensando' lua/ lib/ src/

# Lanzar servidor local LFM3-1.7B y probar salud
./scripts/start_llama_liquid.sh
curl -s http://127.0.0.1:9931/health
```

---

## 3. Estándares de Código

### C11 (`src/*.c`, `src/kitsu.h`)
- Compila sin advertencias bajo `-std=c11 -O2 -Wall -Wextra -Werror=implicit-function-declaration`.
- Valida asignaciones, longitudes de `snprintf` y punteros Wayland / `sd-bus`.
- Mantén `wayland_ui.c` con región de entrada acotada (`wl_surface_set_input_region`) para respetar el *click-through*.

### C++17 y C99 (`src/qwen_native.cpp`, `src/qwen_runner.cpp`, `src/qwen_mmap_guard.c`)
- Valida punteros nulos en X11 (`Display*`) y D-Bus (`GDBusConnection*`).
- Protege el estado compartido entre hilos con `std::mutex`.
- En `qwen_mmap_guard.c`, evita bloqueos largos en el hilo inyectado vía `LD_PRELOAD`.

### Lua 5.3 (`lua/brain.lua`, `lib/*.lua`, `lib/skills/*.lua`)
- Declara variables y funciones como `local` para no contaminar `_G`.
- Envuelve llamadas nativas o de introspección (`lgi`, `qwen_native`, `kitsu_layer_shell`) en `pcall`.
- En `lua/brain.lua`, respeta el protocolo de eventos (`on_init`, `on_tick`, `on_mpris`, `on_window`, `on_premid`, `on_ai_result`, `on_click`, `on_mode_change`) y mantén la recarga segura con `SIGHUP`.

### Recursos Visuales (`assets/states/`, `assets/assistant/`, `assets/sprites/`, `themes/`)
- Conserva fondo 100% transparente (RGBA) y formato PNG sin metadatos EXIF.
- Usa `scripts/generate_sprites.py` cuando actualices el arte maestro `assets/avatar_source.jpg`.
- Respeta los nombres definidos en [`assets/states/README.md`](assets/states/README.md) para que ambos motores carguen las animaciones correctamente.

---

## 4. Guía de Commits

Seguimos [Conventional Commits](https://www.conventionalcommits.org/):

- `feat:` Nuevas funcionalidades (ej. `feat: agregar fisica de alzado al presionar en Wayland`).
- `fix:` Corrección de errores (ej. `fix: desactivar reasoning_budget en llama-server para LFM3`).
- `refactor:` Reestructuración interna sin alterar comportamiento externo.
- `perf:` Mejoras de rendimiento, CPU o memoria.
- `docs:` Actualizaciones de `README.md`, `agents.md` o documentación de carpetas.
- `chore:` Mantenimiento de build, scripts o empaquetado.

---

## 5. Checklist para Pull Requests

1. Crea una rama descriptiva (`git checkout -b feat/mi-mejora`).
2. Verifica que `make all` compile sin advertencias ni errores.
3. Verifica sintaxis Lua (`luac -p`) y Bash (`bash -n`).
4. Confirma que no se introdujeron emojis ni indicadores `"Pensando..."`.
5. Confirma que `llama-server` respeta el límite de 3 hilos y `nice -n 15`.
6. Actualiza la documentación de la carpeta afectada si agregas archivos o variables nuevas.
