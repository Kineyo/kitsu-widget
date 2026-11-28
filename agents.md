# AGENTS.md — Developer & AI Agent Guide for Kitsu

> **Purpose:** Definitive technical reference for AI agents, contributors, and core developers working on, modifying, and building **Kitsu (v3.0.0)**.

---

## 1. Project Overview & Dual Architecture

Kitsu is a lightweight desktop AI companion and media suite with two complementary runtimes that share the same local inference server (`bin/llama-server` on `127.0.0.1:9931` serving `models/LFM3-1.7B-Q4_K_M.gguf`) and the same PNG animation assets (`assets/states/`):

1. **Native C11 Wayland Engine (`bin/kitsu-widget`, launched via `./run.sh --wayland-beta`):**
   - Pure C11 Wayland client (`zwlr_layer_shell_v1` on `OVERLAY` layer, `wl_shm` double-buffering, per-sprite/bubble click-through via `wl_surface_set_input_region`).
   - 2D premultiplied ARGB8888 software compositor (`src/render.c`) with lift-on-touch/hold, gravity fall, and walk-back physics (`STATE_DRAGGED`, `STATE_FALLING`, `STATE_WALKING`).
   - Embedded Lua 5.3 reactive brain (`lua/brain.lua` via `src/lua_bridge.c`, hot-reloadable with `SIGHUP`).
   - Native event-driven sensors: MPRIS2 over `sd-bus` (`src/sensor_mpris.c`), active window tracking via `ext-foreign-toplevel-list-v1` / `zcosmic_toplevel_info_v1` / `zwlr_foreign_toplevel_manager_v1` (`src/wayland_ui.c`), and browser activity HTTP listener (`src/sensor_premid.c` on port `9932`).
   - Asynchronous RAG + local `llama-server` lifecycle manager (`src/rag_llm.c`).

2. **Hybrid Lua 5.3 + GTK3/Cairo Suite (`lib/main.lua`, launched via `./run.sh` or `./bin/kitsu`):**
   - Full GTK3 UI with floating chat/settings panel (`lib/chat.lua`), MPRIS2 mini-player (`lib/player.lua`), synchronized LRCLIB lyrics (`lib/lyrics.lua`, `lib/lyrics_bubble.lua`), telemetry bubbles (`lib/bubbles.lua`), cursor text-action menu (`lib/text_popup.lua`), modular theme engine (`lib/theme_manager.lua`), and OpenClaw skill runner (`lib/openclaw_agent.lua`, `lib/skills/`).
   - Native Wayland layer-shell support via `lib/kitsu_layer_shell.so` (`src/kitsu_layer_shell.c` + `lib/wayland_layer.lua`), with transparent fallback to X11/XWayland.
   - Optional C++17 native module `lib/qwen_native.so` (`src/qwen_native.cpp`) and `LD_PRELOAD` page guard `lib/libqwen_mmap_guard.so` (`src/qwen_mmap_guard.c`).

---

## 2. Complete Codebase Map

```text
.
├── Makefile                      # Builds bin/kitsu-widget and lib/kitsu_layer_shell.so (auto-falls back to build/sysroot)
├── CMakeLists.txt                # Builds C++17/C99 modules: qwen_native.so, libqwen_mmap_guard.so, kitsu-bin
├── install.sh                    # System/local installer
├── run.sh                        # Main launcher (--wayland-beta, --mode, --theme, --foreground, --install)
├── README.md                     # Public user & developer overview
├── agents.md                     # This technical reference
├── CONTRIBUTING.md               # Contribution & code style rules
├── RELEASE_NOTES.md              # Release changelog (v3.0.0, v2.4.1)
├── DIAGNOSTICO.md                # Technical audit & resolution tracker
│
├── src/                          # Native C11 / C++17 / C99 source code (see src/README.md)
│   ├── kitsu.h                   # Core structs, 12-state enum, module APIs
│   ├── main.c                    # Event loop (poll + signalfd + timerfd + eventfd) & physics state machine
│   ├── wayland_ui.c              # wl_shm, zwlr_layer_shell_v1, wl_pointer drag/press/release, toplevel sensors
│   ├── render.c                  # ARGB8888 software renderer, poses, speech bubble, ground shadow
│   ├── png_loader.c              # PNG decoder, widget 112px sprites, assistant sequences/blinks/talking loader
│   ├── rag_llm.c                 # Auto-starts llama-server (nice 15, <=3 cores), RAG fetchers, LFM3 completion
│   ├── lua_bridge.c              # Embedded Lua 5.3 bridge exposing widget.* API
│   ├── sensor_mpris.c            # Event-driven sd-bus MPRIS2 watcher
│   ├── sensor_premid.c           # Local HTTP JSON server on 127.0.0.1:9932/event
│   ├── config.c                  # Persistent JSON config (~/.config/kitsu-widget/config.json)
│   ├── json_mini.c               # Minimal JSON parser/escaper, UTF-8/LRC/HTML helpers
│   ├── font_es.h                 # Embedded 8x16 Spanish UTF-8 bitmap font
│   ├── kitsu_layer_shell.c       # Lua 5.3 C module adapting GTK3 GdkWindow to zwlr_layer_shell_v1
│   ├── qwen_native.cpp           # C++17 hooks (X11/XFixes/XI2, GDBus MPRIS2, llama_ensure, RSS stats)
│   ├── qwen_mmap_guard.c         # C99 LD_PRELOAD mmap cache eviction helper
│   ├── qwen_runner.cpp           # C++ binary wrapper launcher
│   └── include/                  # Lua 5.3 headers & llama.h stub
│
├── lua/                          # C11 engine reactive script (see lua/README.md)
│   └── brain.lua                 # State selection, contextual classification, idle collab rotation, RAG prompts
│
├── lib/                          # Lua 5.3 + GTK3/Cairo suite (see lib/README.md)
│   ├── main.lua, config.lua, widget.lua, png_animator.lua, wayland_layer.lua
│   ├── ai_engine.lua, model_manager.lua, chat.lua, player.lua, mpris.lua
│   ├── lyrics.lua, lyrics_bubble.lua, bubbles.lua, text_popup.lua, launcher.lua
│   ├── animator.lua, avatar_customizer.lua, avatar_manager.lua, theme_manager.lua
│   ├── theme_downloader.lua, openclaw_agent.lua, fetchers.lua, dbus_listener.lua
│   ├── icons.lua, utils.lua, json.lua, ollama.lua
│   └── skills/                   # OpenClaw skills (see lib/skills/README.md)
│
├── protocols/                    # 7 Wayland / COSMIC / xdg-shell XML protocol files (see protocols/README.md)
├── assets/                       # Icons, sprites, assistant pack, and states pack (see assets/README.md)
│   ├── states/                   # Primary 21 PNGs + anim.json for assistant mode (see assets/states/README.md)
│   ├── assistant/                # Lightweight fallback assistant PNGs (see assets/assistant/README.md)
│   ├── sprites/                  # 112px circular/square widget sprites
│   └── icons/                    # Monochrome Cairo/PNG UI icons
├── bin/                          # Launchers and compiled binaries (see bin/README.md)
├── models/                       # GGUF models (gitignored) & Modelfile (see models/README.md)
├── scripts/                      # Helper & packaging scripts (see scripts/README.md)
├── themes/                       # Modular themes: default, navi_lain, template (see themes/README.md)
├── userscript/                   # Browser PreMiD bridge userscript (see userscript/README.md)
└── packaging/                    # Arch PKGBUILD, macOS DMG, Windows NSIS (see packaging/README.md)
```

---

## 3. Toolchain & Compilation

### A. Building the Native Wayland Engine (`bin/kitsu-widget` + `lib/kitsu_layer_shell.so`)

System prerequisites on Debian / Ubuntu / Pop!_OS:
```bash
sudo apt-get install -y \
    build-essential gcc make curl \
    libwayland-dev libwayland-bin libcurl4-gnutls-dev libsystemd-dev zlib1g-dev
```
Note: If `pkg-config` or system `-dev` headers are absent, `Makefile` automatically detects and falls back to `build/sysroot/` (headers/scanner extracted from `.deb` archives) and compiles static `build/lua/liblua.a` (`Lua 5.3.6`).

```bash
make clean && make all
```
Outputs:
- `bin/kitsu-widget`: Native C11 Wayland daemon.
- `lib/kitsu_layer_shell.so`: Lua 5.3 Wayland layer-shell adapter for GTK3.

### B. Building `llama.cpp` (`bin/llama-server`) for `LiquidAI/LFM3-1.7B`

LFM3 uses a tri-hybrid architecture (`LLM_ARCH_LFM3`) requiring a modern `llama.cpp` build:
```bash
git clone --depth 1 https://github.com/ggml-org/llama.cpp.git build/llama.cpp
cmake -S build/llama.cpp -B build/llama.cpp-build \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
    -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_EXAMPLES=OFF \
    -DLLAMA_BUILD_TOOLS=ON -DLLAMA_BUILD_SERVER=ON \
    -DLLAMA_BUILD_APP=OFF -DLLAMA_OPENSSL=OFF -DLLAMA_BUILD_UI=OFF \
    -DGGML_NATIVE=ON -DGGML_OPENMP=ON
cmake --build build/llama.cpp-build --target llama-server -j3
cp build/llama.cpp-build/bin/llama-server bin/llama-server && chmod 755 bin/llama-server
```

### C. Building C++17 / C99 Hybrid GTK Extensions (`CMakeLists.txt`)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j3
```
Produces `lib/qwen_native.so`, `lib/kitsu_native.so`, `lib/libqwen_mmap_guard.so`, `bin/kitsu-bin`, and `bin/qwen-widget-bin`.

---

## 4. Running, Developing & Verification Commands

- **Start Native Wayland Engine:** `./run.sh --wayland-beta`
- **Start Lua/GTK3 Suite:** `./run.sh` (or `./run.sh --foreground`)
- **Start Standalone Local LLM Server:** `./scripts/start_llama_liquid.sh`
- **Hot-reload `lua/brain.lua` and PNGs:** `kill -HUP $(pgrep -x kitsu-widget)`
- **Toggle mode (`widget` <-> `assistant`) live:** `kill -USR1 $(pgrep -x kitsu-widget)`
- **Run unit tests and syntax checks (`test_c11`, `test_lua`, `luac`, `bash -n`):**
  ```bash
  make test
  ```
- **Syntax check all Lua files:**
  ```bash
  build/lua/lua-5.3.6/src/luac -p lua/brain.lua lib/*.lua lib/skills/*.lua
  ```
- **Verify zero `"Pensando..."` regressions:**
  ```bash
  grep -rn -i 'pensando' lua/ lib/ src/
  ```
- **Verify linked shared libraries:**
  ```bash
  ldd bin/kitsu-widget lib/kitsu_layer_shell.so bin/llama-server
  ```

---

## 5. Architectural Invariants for Autonomous Agents

Agents modifying this repository **MUST** obey these rules:

### A. CPU Cores, Priority & Process Lifecycle
- **Max 3 CPU cores:** Every local `llama-server` invocation (`scripts/start_llama_liquid.sh`, `src/rag_llm.c`, `src/qwen_native.cpp`, `lib/ai_engine.lua`, `lib/config.lua`) MUST clamp threads (`-t` and `-tb`) to `1..3` (default `3`).
- **Low Scheduling Priority (`nice -n 15`):** Always spawn `llama-server` with `nice -n 15` or `setpriority(PRIO_PROCESS, 0, 15)`.
- **No Orphaned Daemons:** On Linux, `src/rag_llm.c` sets `prctl(PR_SET_PDEATHSIG, SIGTERM)` in the forked child and cleans up on shutdown.
- **Memory Hygiene:** Balance `cr:save()`/`cr:restore()` in Cairo, run incremental Lua GC (`collectgarbage("step", 100)`), and release PNG/buffer allocations cleanly (`assets_destroy`).

### B. Zero-Emoji & Zero-Thinking Policy
- **Zero Emojis:** Never insert Unicode emojis into UI labels, tooltips, notifications, terminal logs, or Markdown documentation. Use vector geometry (`lib/icons.lua`) and plain typographic tags.
- **Zero "Pensando..." / Thinking Output:**
  - Never display `"Pensando..."` bubbles or animated thinking dots in either engine.
  - Never transition to a `thinking` state; keep `ai_busy` internal while keeping contextual animations active.
  - Always launch `llama-server` with `--reasoning off --reasoning-budget 0` so `LFM3-1.7B` writes directly to `message.content` instead of `message.reasoning_content`.

### C. State Machine & Lift-on-Touch Physics
- `src/kitsu.h` defines 12 states (`STATE_IDLE`, `STATE_MUSIC`, `STATE_VIDEO`, `STATE_CODING`, `STATE_MUSIC_CODING`, `STATE_COLLAB_LAPTOP`, `STATE_COLLAB_PHONE`, `STATE_COLLAB_BOOK`, `STATE_DRAGGED`, `STATE_FALLING`, `STATE_WALKING`, `STATE_TALKING`) mapped directly to `assets/states/`.
- Touching or holding button 1 on the character MUST immediately lift her (`STATE_DRAGGED` / `dragged.png`), and releasing MUST transition through gravity fall (`STATE_FALLING` / `falling.png`) and walk-back (`STATE_WALKING` / `walking.png`) before resuming contextual state.
- Talking (`*_talking.png`) and natural blink (`*_blink.png`) overlay cleanly onto the active contextual state without interrupting physics.

### D. Non-Blocking Event Loops
- Never block `Gtk.main()` (Lua) or the `poll()` loop in `src/main.c` with synchronous network or LLM I/O.
- Use `rag_llm.c` worker thread + `eventfd` in C11, and `Gio.Subprocess` / `GLib.timeout_add` in Lua.

### E. Security & Configuration Paths
- Store user preferences in `~/.config/kitsu/config.json` (GTK suite) and `~/.config/kitsu-widget/config.json` (C11 engine).
- Store Cloud API keys exclusively in `~/.config/kitsu/secrets.json` with mode `0600`.
- Never use interpolated shell strings (`bash -c ...`) with untrusted window titles or web inputs; use vectorized `Gio.Subprocess.new` arguments.
