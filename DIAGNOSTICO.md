# Diagnóstico Técnico de Arquitectura y Fallos (`kitsu-widget`)

## Estado de Resolución (Actualizado: 2026-11-28 — v3.0.0)

| Hallazgo de la Auditoría (2026-11-26 / 2026-11-28) | Estado | Solución Implementada |
| :--- | :--- | :--- |
| Auditoría Extrema P0/P1 (Inyección shell, RCE `/bash`, fugas Wayland, data races C11/C++17, CI/CD, empaquetado) | **Resuelto** | Eliminado `bash -c` en Lua/skills, confirmación modal en `tool:bash`, tokens por `curl -K -` stdin y `0600` atómico, Zip Slip/path traversal bloqueados, CORS/tokens/timeouts en `sensor_premid.c`, `_Atomic bool` + `CURLOPT_XFERINFOFUNCTION` en C11, `toplevel_ctx_t`/UAF y detección `wl_output` en `wayland_ui.c`, `bilerp_premul_argb` en `png_loader.c`, `LC_NUMERIC=C` + `json.lua` estricto + `make test` (`test_c11` + `test_lua`). |
| Sin `zwlr_layer_shell_v1` / ejecución forzada en XWayland | **Resuelto** | Motor nativo C11 (`src/wayland_ui.c`) en capa `OVERLAY` + puente GTK3 (`src/kitsu_layer_shell.c`, `lib/wayland_layer.lua`) y detección Wayland en `run.sh` / `bin/kitsu`. |
| Sin *click-through* (`wl_surface_set_input_region`) | **Resuelto** | `update_input_region()` en `src/wayland_ui.c` restringe entrada al rectángulo del personaje y la burbuja visible. |
| Desajuste de argumentos en `qwen_native.llama_ensure` | **Resuelto** | Corregido en `lib/ai_engine.lua` (7 argumentos), alineado puerto `9931`, límite <= 3 núcleos y `nice -n 15`, más fallback directo vía `Gio.Subprocess`. |
| Faltaba arranque automático / modelo moderno | **Resuelto** | `bin/llama-server` compilado desde `llama.cpp` con soporte `lfm3`, modelo `models/LFM3-1.7B-Q4_K_M.gguf`, gestionado por `src/rag_llm.c` y `lib/ai_engine.lua`. |
| Bloqueos D-Bus síncronos y alto consumo de polling | **Resuelto** | En el motor C11, `src/sensor_mpris.c` usa `sd-bus` event-driven en hilo dedicado y `src/main.c` multiplexa con `poll()` + `eventfd` + `timerfd`. |
| Compilación en host sin `pkg-config` ni `-dev` globales | **Resuelto** | `Makefile` detecta sysroot local en `build/sysroot` y compila `build/lua/liblua.a` estática para generar `bin/kitsu-widget` y `lib/kitsu_layer_shell.so`. |
| Modelo Qwen3 emitía `<think>` y UI mostraba `"Pensando..."` | **Resuelto** | Migrado a `LiquidAI/LFM3-1.7B` con `--reasoning off --reasoning-budget 0` y eliminados todos los textos/puntos `"Pensando..."`. |

---

## Auditoría Histórica (2026-11-26)

**Fecha de auditoría:** 2026-11-26  
**Entorno verificado:** Pop!_OS 24.04 Linux `7.2.15-76070215-generic` (`x86_64`, 8 hilos CPU, 15 GiB RAM), Wayland (`WAYLAND_DISPLAY=wayland-1`), escritorio **COSMIC v1.11.0** (`XDG_CURRENT_DESKTOP=COSMIC`, `XDG_SESSION_TYPE=wayland`).  
**Capacidades verificadas en el compositor Wayland en vivo:** `zwlr_layer_shell_v1 v5`, `wl_compositor v5`, `wl_shm v2`, `wl_seat v9`, `ext_foreign_toplevel_list_v1 v1`, `zcosmic_toplevel_info_v1 v3`.

---

## 1. Mapa de Arquitectura Actual

### 1.1 Flujo de ejecución y acoplamiento de componentes
1. **Lanzadores Shell y Binario C++:**
   - `run.sh` (`run_widget`, L15–39) detiene instancias previas (`pkill -f "lua.*main.lua"`, L21), exporta `GDK_BACKEND=x11` (L28) y ejecuta `bin/kitsu`.
   - `bin/kitsu` (L48–54) vuelve a exportar `GDK_BACKEND=x11` (L44) y ejecuta `bin/kitsu-bin`.
   - `src/qwen_runner.cpp` (`main`, L68–141) fija `LUA_PATH`, `LUA_CPATH`, `LD_LIBRARY_PATH` y `GDK_BACKEND=x11` (L90), y reemplaza el proceso vía `execv`/`execvp` por `lua5.3 lib/main.lua` (L115–138).
2. **Runtime Lua 5.3 + LGI (GTK3) + C++17 (`qwen_native.so`):**
   - `lib/main.lua` (L19–95) exige `lgi` + `Gtk 3.0` + `GLib`, inicializa `Gtk.init()` (L53), aplica el tema (`theme_manager.apply_theme`, L63), construye el widget (`widget.build()`, L77; `widget.start()`, L78) y entra al bucle `Gtk.main()` (L92).
   - `src/qwen_native.cpp` (`luaopen_qwen_native`, L1251–1258) expone a Lua:
     - Hooks de selección X11/XFixes/XInput2 (`selection_hook_loop`, L175–293; `get_native_cursor`, L101–132).
     - Utilidades geométricas (`l_clamp_rect`, L367; `l_compute_dock_position`, L386; `l_lerp_point`, L459).
     - IPC multimedia MPRIS2 sobre GDBus síncrono (`query_mpris_bus`, L515; `enumerate_mpris_players`, L642; `l_media_get_state`, L722; `l_media_control`, L786).
     - Gestión del proceso `llama-server` y memoria (`l_llama_ensure`, L990; `l_llama_stop`, L1089; `l_llama_status`, L1099; `l_trim_memory`, L1119; `l_get_memory_stats`, L1138; `l_verify_gguf`, L1180).
   - `src/qwen_mmap_guard.c` (`guard_worker`, L43–51; `reclaim_cold_gguf_pages`, L19–41) inyecta vía `LD_PRELOAD` un hilo que ejecuta `madvise(..., MADV_DONTNEED)` cada 1.5 s sobre mapeos `.gguf` y `malloc_trim(0)`.
   - Módulos Lua acoplados al hilo GTK principal: `lib/widget.lua`, `lib/bubbles.lua`, `lib/lyrics_bubble.lua`, `lib/player.lua`, `lib/chat.lua`, `lib/text_popup.lua`, `lib/launcher.lua`, `lib/animator.lua`, `lib/mpris.lua`, `lib/lyrics.lua`, `lib/fetchers.lua`, `lib/dbus_listener.lua`, `lib/ai_engine.lua`, `lib/model_manager.lua`, `lib/theme_manager.lua`, `lib/config.lua`, `lib/utils.lua`.

### 1.2 Compilación y ejecución observada
- **Compilación definida en `CMakeLists.txt` (L10–54):** requiere `cmake`, `glib-2.0`, `gio-2.0`, `x11`, `xfixes`, `xi`, generando `lib/qwen_native.so`, `lib/kitsu_native.so`, `lib/libqwen_mmap_guard.so`, `bin/kitsu-bin` y `bin/qwen-widget-bin`. `install.sh` (`build_native_cpp`, L141–161) hace fallback a `g++`/`gcc`.
- **Estado en vivo del sistema:** En la inspección de procesos (`ps -o pid,rss,vsz,stat,cmd -p 1924`), la instancia instalada en `/opt/kitsu` (`/opt/kitsu/bin/../bin/lua5.3 /opt/kitsu/bin/../lib/main.lua`) consume **99,396 KB RSS (~97 MiB)** y **804,496 KB VSZ (~785 MiB)** en reposo, ejecutándose bajo XWayland (`GDK_BACKEND=x11`).
- **Compilación estricta actual en este host (`-Wall -Wextra`):**
  - `g++ -std=c++17 -O2 -Wall -Wextra -fsyntax-only src/qwen_native.cpp -Isrc/include` **FALLA** con error fatal: `gio/gio.h: No existe el archivo o el directorio` (sin `pkg-config --cflags glib-2.0 gio-2.0`) y con `glib-2.0 gio-2.0` **FALLA** por `X11/Xlib.h: No existe el archivo o el directorio` (`pkg-config` tampoco tiene los `.pc` de `x11`, `xfixes`, `xi`, y `cmake` no está instalado).
  - `gcc -O2 -Wall -Wextra -fsyntax-only src/qwen_mmap_guard.c`: compila con salida 0.
  - `g++ -std=c++17 -O2 -Wall -Wextra -fsyntax-only src/qwen_runner.cpp`: compila con salida 0.

---

## 2. Análisis de Capa Gráfica y Ventana

1. **Mecanismo de creación de ventana:**
   - El widget **NO utiliza Wayland nativo ni `zwlr_layer_shell_v1`**. Fuerza el backend X11/XWayland explícitamente en tres puntos: `run.sh:28` (`export GDK_BACKEND=x11`), `bin/kitsu:44` (`export GDK_BACKEND=x11`) y `src/qwen_runner.cpp:90` (`setenv("GDK_BACKEND", "x11", 0)`).
   - Todas las ventanas se crean como ventanas `Gtk.Window` sobre GTK3/XWayland:
     - Burbuja principal (`lib/widget.lua:296-308`): `Gtk.WindowType.POPUP`, `type_hint = Gdk.WindowTypeHint.DOCK`, `win:set_keep_above(true)`.
     - Burbuja de datos (`lib/bubbles.lua:69-78`), letras (`lib/lyrics_bubble.lua:76-86`) y etiquetas del lanzador (`lib/launcher.lua:215-224`): `Gtk.WindowType.POPUP`, `type_hint = Gdk.WindowTypeHint.TOOLTIP`, `set_keep_above(true)`.
     - Mini-reproductor (`lib/player.lua:338-350`) y botones radiales (`lib/launcher.lua:306-317`): `Gtk.WindowType.POPUP`, `type_hint = Gdk.WindowTypeHint.DOCK`, `set_keep_above(true)`.
     - Panel de chat (`lib/chat.lua:1320-1331`) y menú de texto (`lib/text_popup.lua:373-383`): `Gtk.WindowType.TOPLEVEL`, `type_hint = Gdk.WindowTypeHint.UTILITY`, `set_keep_above(true)`.
2. **Capa (`layer`) real de ejecución:**
   - Al correr bajo XWayland como `POPUP`/`TOPLEVEL` sin `zwlr_layer_shell_v1`, **no pertenece a ninguna capa de layer-shell (`BACKGROUND`/`BOTTOM`/`TOP`/`OVERLAY`)**. En COSMIC, las superficies XWayland override-redirect/flotantes quedan por debajo de los paneles/docks nativos de Wayland, overlays del sistema y ventanas fullscreen.
3. **Gestión de región de entrada (`wl_surface_set_input_region`):**
   - **Inexistente.** No hay llamadas a `wl_surface_set_input_region` ni `gdk_window_input_shape_combine_region` en ningún archivo del repositorio. Toda el área rectangular de cada ventana (incluidos márgenes transparentes y sombras) intercepta clics y eventos de puntero/scroll.

---

## 3. Causa Raíz de Fallos Actuales

### [CRÍTICO - impide arrancar o crashea]
1. **Desajuste de argumentos entre Lua y C++ en `llama_ensure` (rompe el arranque de `llama-server`):**
   - `lib/ai_engine.lua:144` invoca `qwen_native.llama_ensure(model_path, ctx_size, threads)` (3 argumentos).
   - `src/qwen_native.cpp:990-997` (`l_llama_ensure`) espera 7 argumentos: `(server_bin, model_path, port, ctx_size, threads, native_lib_dir, guard_so_path)`.
   - Al tomar `arg 1` (`model_path`) como `server_bin`, `arg 2` (`ctx_size`) como `model_path` y `arg 3` (`threads`) como `port`, el hijo en `src/qwen_native.cpp:1042-1052` ejecuta `execl(model_path, ..., "--port", "4", ...)` intentando ejecutar el archivo `.gguf` como binario ELF y muere con `_exit(127)`. Posteriormente `ai_engine.lua:152-181` agota los 40 reintentos de `/health` y falla la inferencia local.
2. **Campo `ready` faltante en `l_llama_status`:**
   - `lib/ai_engine.lua:154-158` comprueba `if st and st.ready then`, pero `src/qwen_native.cpp:1099-1117` (`l_llama_status`) solo rellena `running`, `pid`, `model` y `port`, omitiendo `ready`.
3. **Desajuste de clave en `l_poll_selection`:**
   - `src/qwen_native.cpp:322-342` (`l_poll_selection`) devuelve `{ type = "clipboard" | "selection", text = ... }`.
   - `lib/text_popup.lua:837-840` comprueba `if ev.clipboard_copied then`, clave que nunca existe en la tabla devuelta por C++.
4. **Compilación nativa rota en el sistema actual:**
   - `src/qwen_native.cpp:47,50-52` depende de `X11/Xlib.h`, `Xfixes.h`, `XI2.h` y `gio/gio.h`. En este host no existen `x11.pc`, `xfixes.pc`, `xi.pc` ni `X11/Xlib.h`, ni `cmake` instalado, por lo que `g++ -std=c++17 -O2 -Wall -Wextra` aborta con error fatal y `CMakeLists.txt` no puede ejecutarse.
5. **Modelo GGUF truncado aceptado por `l_verify_gguf`:**
   - `/opt/kitsu/models/qwen3.0-0.8b.gguf` ocupa solo **60 MB** (`62,817,115` bytes), muy por debajo de `min_mb = 200` declarado en `lib/model_manager.lua:33`, pero `src/qwen_native.cpp:1196` (`l_verify_gguf`) valida cualquier archivo `>= 1 MB` (`1024 * 1024`).
6. **Data race sin mutex sobre `g_last_primary_text`:**
   - `src/qwen_native.cpp:99` declara `static std::string g_last_primary_text;` compartida entre el hilo `selection_hook_loop` (L263-284, acceso **sin** `g_sel_mutex`) y el hilo principal Lua en `l_suppress_selection` (L349-350, acceso **con** `g_sel_mutex`). La escritura concurrente sobre `std::string` constituye comportamiento indefinido (corrupción de heap / segfault).
7. **Rutas legacy hardcodeadas y dependencias rotas en `llama-server`:**
   - `src/qwen_runner.cpp:73,106` referencia `/opt/qwen-widget` en vez de `/opt/kitsu`.
   - `ldd /opt/kitsu/bin/llama-server` muestra `libllama.so => not found`, `libggml.so => not found`, `libggml-base.so => not found` fuera de scripts que exporten `LD_LIBRARY_PATH=/opt/kitsu/lib/native`.

### [VISUAL - capa/render/clics rotos]
1. **Sin `zwlr_layer_shell_v1` (capa `OVERLAY` ausente):**
   - El uso forzado de `GDK_BACKEND=x11` (`run.sh:28`, `bin/kitsu:44`, `src/qwen_runner.cpp:90`) impide usar `zwlr_layer_shell_v1` en capa `3` (`ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY`), por lo que el widget no garantiza always-on-top real sobre paneles COSMIC ni ventanas a pantalla completa.
2. **Posicionamiento y foco inestables en Wayland/COSMIC:**
   - `Gtk.WindowType.POPUP` + `win:move(wx, wy)` (`lib/widget.lua:143,397,559`, `lib/bubbles.lua:332`) depende de coordenadas globales X11, que XWayland/COSMIC aísla o desalinea entre monitores y factores de escala.
3. **Sin click-through (`wl_surface_set_input_region`):**
   - No se restringe la región de entrada al sprite ni a la burbuja visible; los márgenes transparentes de las ventanas bloquean clics y scroll del usuario en el escritorio.
4. **Tracking de puntero limitado a X11:**
   - `get_native_cursor` (`src/qwen_native.cpp:101-132`) abre y cierra una conexión `XOpenDisplay(nullptr)` en cada invocación (L105, L115) y solo lee coordenadas en ventanas XWayland, fallando sobre clientes Wayland nativos.

### [RENDIMIENTO - bloqueos o alto uso de RAM/CPU]
1. **Llamadas D-Bus síncronas bloqueantes en el hilo principal de UI:**
   - `lib/mpris.lua:131,183` llama desde el hilo principal GTK a `qwen_native.media_get_state()` (`src/qwen_native.cpp:722-784`), que ejecuta `g_bus_get_sync`, `ListNames` síncrono (450 ms timeout, L646-650) y por cada bus `Get` (350 ms, L520-524) + `GetAll` (450 ms, L541-545). Si un reproductor no responde, el render de toda la UI se congela.
2. **Polling agresivo y animaciones a 60 FPS innecesarias:**
   - `src/qwen_native.cpp:288`: hilo de selección haciendo wake-up cada 12 ms (`usleep(12000)`, ~83 Hz).
   - `lib/text_popup.lua:832`: `GLib.timeout_add(..., 35, ...)` sondeando `poll_selection()` cada 35 ms; además `proximity_timer` cada 200 ms (L717).
   - `lib/mpris.lua:317`: timer cada 250 ms que invoca `mpris.get_position()` síncrono cada 1.5 s (L320-322).
   - `lib/animator.lua:42`, `lib/bubbles.lua:254`, `lib/lyrics_bubble.lua:197`: timers Cairo a `ANIM_FPS = 60` (cada 16 ms).
   - `lib/fetchers.lua:290`: timer de reloj cada 1000 ms que fuerza `widget.window:queue_draw()` (`lib/widget.lua:479`).
   - `src/qwen_mmap_guard.c:46`: ejecuta `madvise(..., MADV_DONTNEED)` cada 1.5 s sobre el `.gguf` completo (salvo 8 MB), forzando page-faults de disco continuos durante la inferencia.
3. **Creación constante de subprocesos externos:**
   - `lib/ai_engine.lua:161,203` (`curl`), `lib/lyrics.lua:38` (`curl`), `lib/fetchers.lua:82` (`curl`), `lib/text_popup.lua:852,857` (daemons `wl-paste -w` + `sh`), `lib/text_popup.lua:322,349` (`bash`).
4. **Huella de memoria elevada:**
   - **97 MiB RSS** (~99.4 MB) en reposo solo por mantener Lua + LGI + GTK3 + Cairo + Pango + XWayland antes de cargar ningún LLM.
5. **Inferencia LLM lenta y sin prompt caching:**
   - `lib/ai_engine.lua:336-341` lanza peticiones con `max_tokens = 256`, timeout de `45` segundos y sin `cache_prompt: true` sobre modelos Qwen3 que además emiten bloques `<think>...</think>` antes de la respuesta.
