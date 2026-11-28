# Ejecutables y Lanzadores (`bin/`)

Contiene los scripts de línea de comandos y los binarios nativos compilados del proyecto.

---

## Scripts Incluidos en el Repositorio

| Archivo | Descripción |
| :--- | :--- |
| `kitsu` | Lanzador principal de la suite Lua 5.3 + GTK3: configura `LUA_PATH`, `LUA_CPATH`, `LD_LIBRARY_PATH`, detecta Wayland (`lib/kitsu_layer_shell.so`), detiene instancias previas y arranca `bin/kitsu-bin` o `lua5.3 lib/main.lua`. |
| `kitsu-power` | Control de servicio y energía (`on`, `off`, `restart`, `toggle`): inicia o detiene `kitsu`, `kitsu-widget` y `llama-server` (puerto `9931`). |
| `kitsu-avatar` | Herramienta CLI para recortar al centro (1:1) y aplicar una imagen como avatar del widget (`./bin/kitsu-avatar <imagen>` o `--reset`). |
| `qwen-widget`, `qwen-power`, `qwen-avatar` | Alias de compatibilidad hacia `kitsu`, `kitsu-power` y `kitsu-avatar`. |

## Binarios Compilados

| Binario | Origen | Estado en Git |
| :--- | :--- | :--- |
| `kitsu-widget` | Compilado desde [`../src/`](../src/README.md) con `make all`. Motor nativo Wayland C11 (`./run.sh --wayland-beta`). | Rastreado (binario beta) |
| `llama-server` | Compilado desde `llama.cpp` con soporte `lfm3`. Servidor local en `127.0.0.1:9931` (`--reasoning off --reasoning-budget 0`, máx. 3 núcleos, `nice` 15). | Ignorado en `.gitignore` |
| `kitsu-bin`, `qwen-widget-bin`, `lua5.3` | Generados opcionalmente al compilar con `CMakeLists.txt` o `install.sh`. | Ignorados en `.gitignore` |
