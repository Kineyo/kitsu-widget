# Notas de Lanzamiento / Release Notes: Kitsu Desktop AI & Media Suite

**Versión actual:** `v3.0.0` (Noviembre 2026)  
**Arquitectura:** Dual — Motor Nativo Wayland C11 + Suite Híbrida Lua 5.3 / GTK3  
**Licencia:** MIT  
**Repositorio Oficial:** [https://github.com/Kineyo/kitsu-widget](https://github.com/Kineyo/kitsu-widget)

---

## v3.0.0 (Noviembre 2026)

### 0. Endurecimiento de Seguridad, Estabilidad C11/C++17 y Suite de Pruebas
- **Cero inyecciones `bash -c`:** `lib/text_popup.lua` y los skills (`screenshot`, `web_search`, `app_launch`) usan `Gio.Subprocess` vectorizado con `STDIN_PIPE`/`Gio.SubprocessLauncher`; `tool:bash` queda desactivado por defecto (`bash = false`) y exige diálogo modal de confirmación explícita; los prompts y payloads HTTP de `lib/ai_engine.lua` pasan por `curl -K -` (`data-raw`) vía `stdin`.
- **Protección de credenciales y rutas:** Creación atómica `0600` para `secrets.json`, bloqueo de *path traversal* en `theme_manager.lua`, validación anti-Zip-Slip en dos fases (`unzip -Z1` + `unzip -Zl`) en `theme_downloader.lua` y CORS/tokens/timeouts estrictos en `sensor_premid.c`.
- **Motor C11 y C++17:** Corrección de fuga/UAF en `wayland_ui.c`, soporte dinámico de escala HiDPI/`wl_output` y detección de ventana activa en Sway/Hyprland/Niri, escalado pre-multiplicado en `png_loader.c`, `_Atomic bool` + `CURLOPT_XFERINFOFUNCTION` + `LD_LIBRARY_PATH` en sensores/RAG, seguridad `async-signal-safe` en `fork()` (`qwen_native.cpp`), historial `/clear` unificado y verificación automatizada (`make test`).

### 1. Motor Nativo Wayland C11 (`bin/kitsu-widget`)
- **Layer-Shell Nativo (`zwlr_layer_shell_v1`):** Renderizado en capa `OVERLAY` (o `TOP` vía `KITSU_LAYER=top`) con doble buffer `wl_shm` ARGB8888 y *click-through* estricto (`wl_surface_set_input_region`).
- **Puente GTK3 Wayland (`lib/kitsu_layer_shell.so`):** Integra las ventanas de la suite Lua/GTK3 directamente sobre `zwlr_layer_shell_v1` con soporte de arrastre sincronizado por *frame callback*.
- **Sensores Event-Driven:** Monitor MPRIS2 por `sd-bus` (`src/sensor_mpris.c`), seguimiento de ventana activa Wayland (`ext-foreign-toplevel-list-v1` / `zcosmic_toplevel_info_v1` / `zwlr_foreign_toplevel_manager_v1`), puente navegador PreMiD en `127.0.0.1:9932/event` (`src/sensor_premid.c`) y RAG en vivo (`src/rag_llm.c`).
- **Cerebro Lua Embebido (`lua/brain.lua`):** Recarga en caliente con `SIGHUP` y cambio de modo en vivo con `SIGUSR1`.

### 2. Integración de `llama.cpp` + `LiquidAI/LFM3-1.7B`
- **Compilación de `llama.cpp` con soporte `lfm3`:** Binario estático `bin/llama-server` compilado desde la rama principal de `ggml-org/llama.cpp` compatible con la arquitectura tri-híbrida `LFM3`.
- **Modelo por defecto:** `LiquidAI/LFM3-1.7B-GGUF` (`models/LFM3-1.7B-Q4_K_M.gguf`, ~1.1 GB) servido en el puerto unificado `127.0.0.1:9931` para ambos motores.
- **Control de CPU y Prioridad:** Límite estricto de **máximo 3 núcleos** (`-t 3 -tb 3`) y prioridad **`nice -n 15`** en `scripts/start_llama_liquid.sh`, `src/rag_llm.c`, `src/qwen_native.cpp` y `lib/ai_engine.lua`, además de `PR_SET_PDEATHSIG` para evitar procesos huérfanos.

### 3. Eliminación de "Pensando..." y Razonamiento Oculto
- Se eliminaron todos los textos `"Pensando..."`, puntos animados y transiciones al estado `thinking` en ambos motores.
- `llama-server` se ejecuta con `--reasoning off --reasoning-budget 0` para que `LFM3-1.7B` genere respuestas directas en `message.content` con menor latencia.

### 4. Física de Alzado al Tocar y Animaciones Completas (`assets/states/`)
- **Alzado inmediato:** Al tocar o mantener presionado el botón izquierdo sobre Kitsu, pasa al instante a `STATE_DRAGGED` (`dragged.png`) elevándose y balanceándose bajo el cursor; al soltar cae por gravedad (`falling.png`) y camina de regreso (`walking.png`).
- **Estados contextuales completos:** Soporte en ambos motores para `1_music`, `2_video`, `4_static`, `5_1_collab_laptop`, `5_2_collab_phone`, `5_3_collab_book`, `6_music_coding`, `7_coding`, además de sus variantes `*_blink.png` (parpadeo natural) y `*_talking.png` (habla sincronizada).
- **Modo `assistant` por defecto** en ambas configuraciones iniciales.

---

## v2.4.1 (Noviembre 2026)

### Resumen Ejecutivo

La versión **2.4.1** consolidó el motor modular de temas, personalización estética sin ramas separadas, endurecimiento de seguridad en subprocesos y pipeline CI/CD multiplataforma en GitHub Actions.

### Novedades de la Versión 2.4.1

1. **Sistema Dinámico de Temas (`themes/`):**
   - Carga dinámica de temas en `themes/<id>/` y `~/.config/kitsu/themes/<id>/`.
   - Incluye tema predeterminado (`default`), tema cyber-noir `navi_lain` y plantilla `template/`.
   - Descargador asíncrono de temas `.zip` (`lib/theme_downloader.lua`).
2. **Contraste y Conmutador Claro / Oscuro:**
   - Alto contraste estricto en modos claro y oscuro con conmutación en caliente desde la UI.
3. **Geometría y Personalizador de Avatar (`lib/avatar_customizer.lua`):**
   - Selector de esquinas rectas vs redondeadas y recorte 1:1 automático de avatar personalizado.
4. **Endurecimiento de Seguridad:**
   - Eliminación de rutas absolutas heredadas y de `bash -c` con interpolación de cadenas; uso vectorizado de `Gio.Subprocess.new` y permisos `0600` para `secrets.json`.
5. **Empaquetado Multiplataforma:**
   - Flujo en `.github/workflows/release.yml` y `packaging/` para `.deb`, `.tar.gz`, Arch Linux, Windows NSIS y macOS `.dmg`.
