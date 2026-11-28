# Cerebro Reactivo Lua (`lua/`)

Este directorio contiene la lógica de comportamiento de alto nivel para el motor nativo Wayland C11 (`bin/kitsu-widget`).

---

## Archivo Principal

- [`brain.lua`](brain.lua): Script Lua 5.3 ejecutado dentro de `bin/kitsu-widget` mediante [`../src/lua_bridge.c`](../src/lua_bridge.c). Puede recargarse en caliente sin reiniciar el proceso enviando `kill -HUP <pid>`.

---

## Responsabilidades de `brain.lua`

1. **Clasificación Contextual:**
   - Interpreta eventos de ventanas Wayland (`on_window`), reproductores MPRIS2 (`on_mpris`) y actividad web (`on_premid`).
   - Selecciona el estado visual correspondiente en [`../assets/states/`](../assets/states/README.md):
     - `music_coding` (música + editor activo)
     - `music` (música reproduciéndose)
     - `video` (`mpv`, `vlc`, `celluloid`, YouTube, Netflix, Crunchyroll, Twitch, etc.)
     - `coding` (`code`, `codium`, `nvim`, `zed`, `helix`, etc.)
     - `collab_laptop` (Google Colab / Jupyter)
     - Rotación en reposo cada 18s y al tocar: `idle` -> `collab_phone` -> `collab_book` -> `collab_laptop`.
2. **Despacho RAG + IA (`LFM3-1.7B`):**
   - Aplica *debounce* (12s en música, 20s en ventanas) y *cooldown* (180s entre comentarios automáticos) con anillo de memoria de los últimos 20 títulos para no repetir comentarios.
   - Invoca `widget.request_ai(...)` en segundo plano sin mostrar mensajes de `"Pensando..."` ni cambiar a estado de espera.
3. **Interacción por Clic:**
   - **Clic izquierdo sobre el personaje:** la física en `src/main.c` lo alza de inmediato al tocar/mantener; al soltar sin arrastre, `brain.lua` rota el estado `collab_*` si está en reposo y solicita un comentario si hay actividad reciente.
   - **Clic sobre la burbuja:** la cierra de inmediato.
   - **Clic central o derecho:** alterna entre modo `assistant` y `widget` (o cierra la burbuja si está visible).

---

## API Expuesta por el Host C11 (`widget.*`)

- `widget.set_state(name)`: Fija el estado contextual (`idle`, `music`, `video`, `coding`, `music_coding`, `collab_laptop`, `collab_phone`, `collab_book`, `talking`).
- `widget.say(text, seconds)`: Muestra la burbuja de diálogo durante `seconds`.
- `widget.hide_bubble()`: Oculta la burbuja.
- `widget.request_ai(job_table)`: Encola una petición asíncrona en `src/rag_llm.c` y devuelve `job_id`.
- `widget.get_mode()` / `widget.set_mode(mode, persist)` / `widget.toggle_mode(persist)`: Consulta o cambia entre `assistant` y `widget`.
- `widget.reload_assets()`: Recarga los PNGs en caliente.
- `widget.now_ms()` / `widget.log(msg)`: Utilidades de tiempo monotónico y log en `stderr`.

---

## Variables de Entorno de Ajuste

- `KITSU_BRAIN_LUA`: Ruta alternativa al script `brain.lua`.
- `KITSU_DEBOUNCE_MUSIC_SEC`: Segundos de espera tras cambio de canción (defecto `12`).
- `KITSU_DEBOUNCE_WINDOW_SEC`: Segundos de espera tras cambio de ventana (defecto `20`).
- `KITSU_COOLDOWN_SEC`: Mínimo de segundos entre comentarios automáticos (defecto `180`).
- `KITSU_BUBBLE_SEC`: Duración de la burbuja de respuesta en segundos (defecto `7`).
