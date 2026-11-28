# Código Fuente Nativo (`src/`)

Este directorio contiene la implementación nativa en **C11** del motor Wayland (`bin/kitsu-widget`), el adaptador Wayland para GTK3 (`lib/kitsu_layer_shell.so`) y las extensiones **C++17 / C99** de la suite Lua/GTK3.

---

## 1. Motor Nativo Wayland C11 (`bin/kitsu-widget`)

Compilado mediante el [`Makefile`](../Makefile) (`make all` o `make bin/kitsu-widget`):

| Archivo | Responsabilidad |
| :--- | :--- |
| `kitsu.h` | Definiciones globales, enum de 12 estados (`kitsu_state_t`), estructuras de configuración, eventos, assets y prototipos entre módulos. |
| `main.c` | Bucle principal no bloqueante (`poll` sobre `wl_display`, `timerfd`, `eventfd` y `signalfd`), máquina física de alzado al presionar, caída por gravedad y caminata de regreso, y señales `SIGHUP`/`SIGUSR1`. |
| `wayland_ui.c` | Cliente Wayland (`zwlr_layer_shell_v1` capa `OVERLAY`, doble buffer `wl_shm`, *click-through* con `wl_surface_set_input_region`), manejo de puntero (alzar/arrastrar/soltar) y sensores de ventana activa (`ext-foreign-toplevel-list-v1`, `zcosmic_toplevel_info_v1`, `zwlr_foreign_toplevel_manager_v1`). |
| `render.c` | Compositor 2D ARGB8888 pre-multiplicado: sombra de contacto, poses por estado, superposición de parpadeo y habla, y burbuja de texto redondeada con tipografía UTF-8. |
| `png_loader.c` | Decodificador PNG propio (`zlib`), generación de sprites 112px en modo widget y carga de secuencias, `anim.json`, parpadeos (`*_blink.png`) y habla (`*_talking.png`) desde [`../assets/states/`](../assets/states/README.md). |
| `rag_llm.c` | Hilo trabajador de inferencia: auto-arranca `bin/llama-server` con `LFM3-1.7B-Q4_K_M.gguf`, máximo 3 núcleos, `nice` 15, `PR_SET_PDEATHSIG` y `--reasoning off --reasoning-budget 0`; consulta RAG en caché/red (LRCLIB, TVMaze, DuckDuckGo, Wikipedia). |
| `lua_bridge.c` | Puente embebido Lua 5.3 que ejecuta [`../lua/brain.lua`](../lua/brain.lua), expone la API `widget.*` y despacha eventos (`on_init`, `on_tick`, `on_mpris`, `on_window`, `on_premid`, `on_ai_result`, `on_click`, `on_mode_change`). |
| `sensor_mpris.c` | Monitor asíncrono de reproductores MPRIS2 sobre `sd-bus` en hilo dedicado (`PropertiesChanged` y `NameOwnerChanged`). |
| `sensor_premid.c` | Servidor HTTP JSON local en `127.0.0.1:9932/event` para recibir actividad de navegador desde [`../userscript/kitsu-premid.user.js`](../userscript/kitsu-premid.user.js). |
| `config.c` | Carga y guardado atómico de `~/.config/kitsu-widget/config.json` (modo por defecto: `assistant`). |
| `json_mini.c` | Utilidades mínimas de JSON, reloj monotónico, mapeo de estados/modos, URL-encoding, limpieza HTML/LRC y limpieza de respuestas LLM. |
| `font_es.h` | Fuente bitmap 8x16 embebida con soporte ASCII + caracteres españoles UTF-8. |

---

## 2. Puente Wayland para GTK3 (`lib/kitsu_layer_shell.so`)

| Archivo | Responsabilidad |
| :--- | :--- |
| `kitsu_layer_shell.c` | Módulo C para Lua 5.3 compilado por `make lib/kitsu_layer_shell.so`. Resuelve símbolos Wayland de `libgdk-3.so.0` por `dlsym` y adapta ventanas GTK3 a `zwlr_layer_shell_v1` con sincronización de arrastre por `wl_surface_frame`. |

---

## 3. Extensiones C++17 / C99 para Suite GTK3 (`CMakeLists.txt`)

Compiladas opcionalmente mediante [`../CMakeLists.txt`](../CMakeLists.txt):

| Archivo | Responsabilidad |
| :--- | :--- |
| `qwen_native.cpp` | Módulo Lua C++ (`lib/qwen_native.so` / `lib/kitsu_native.so`): hooks de selección X11 (`XFixes`/`XI2`), acoplamiento geométrico, IPC MPRIS2 vía GDBus, gestión de `llama-server` (acotado a <= 3 núcleos y `nice` 15), estadísticas RSS y verificación `GGUF`. |
| `qwen_mmap_guard.c` | Biblioteca C99 (`lib/libqwen_mmap_guard.so`) cargada vía `LD_PRELOAD` para liberar páginas limpias mapeadas `.gguf` con `madvise`/`malloc_trim`. |
| `qwen_runner.cpp` | Lanzador binario nativo (`bin/kitsu-bin` / `bin/qwen-widget-bin`) que configura `LUA_PATH`, `LUA_CPATH`, `LD_LIBRARY_PATH` y ejecuta `lib/main.lua`. |
| `include/` | Encabezados C/C++ de Lua 5.3 (`lua.h`, `lualib.h`, `lauxlib.h`, `luaconf.h`, `lua.hpp`). |
